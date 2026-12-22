# Donanım Bağlantıları

Bağlantı şeması: `baglanti_semasi_tum_pinler.png` (düzenlenebilir hali: `baglanti_semasi_tum_pinler.svg`)
Blok diyagram: `blok_diyagram.png` · Durum diyagramı: `durum_diyagrami.png`

## Malzemeler

| Parça | Görevi |
|---|---|
| ESP32-S3-DevKitC-1 N16R8 | Ana denetleyici (16 MB flash, 8 MB PSRAM). Müzikler dahili flash'ta (LittleFS) |
| Waveshare 2" ST7789 TFT (240×320, SPI) | Durum, parça adı ve ses seviyesi ekranı |
| MAX98357A I2S amfi + 8 Ω 3 W hoparlör | Hoparlör çıkışı |
| 6 adet 6×6 mm buton | PLAY, NEXT, PREV, VOL+, VOL−, BACK |

## Pin tablosu

### ST7789 TFT (SPI)

| TFT pini | ESP32-S3 | Açıklama |
|---|---|---|
| VCC | 3V3 | Besleme |
| GND | GND | Toprak |
| DIN | GPIO11 | SPI MOSI |
| CLK | GPIO12 | SPI SCK |
| CS | GPIO10 | Çip seçme |
| DC | GPIO8 | Veri/komut |
| RST | GPIO9 | Reset |
| BL | GPIO14 | Arka ışık |

### MAX98357A (I2S amfi)

| MAX98357A pini | ESP32-S3 | Açıklama |
|---|---|---|
| VIN | 5V | Besleme |
| GND | GND | Toprak |
| BCLK | GPIO5 | I2S bit saati |
| LRC | GPIO6 | I2S sol/sağ saati |
| DIN | GPIO7 | I2S veri |
| SD | 3V3 | Amfiyi açar (boşta kalırsa amfi kapalı kalıyor) |
| GAIN | boşta | 9 dB kazanç |
| + / − | Hoparlör | 8 Ω, 3 W |

### Butonlar

Her butonun bir bacağı GPIO'ya, çapraz bacağı GND'ye bağlıdır. Kodda `INPUT_PULLUP` kullanılır: basılınca pin LOW olur. Yazılımda 40 ms debounce vardır.

| Buton | ESP32-S3 | İşlev |
|---|---|---|
| PLAY | GPIO39 | Oynat / duraklat |
| NEXT | GPIO40 | Sonraki parça |
| PREV | GPIO41 | Önceki parça |
| VOL+ | GPIO42 | Sesi artır (%5) |
| VOL− | GPIO2 | Sesi azalt (%5) |
| BACK | GPIO1 | Durdur, listenin başına dön |

## Güç beslemesi

- **USB beslemesi:** Kart, bilgisayara ESP32-S3'ün USB-C (COM/UART) portundan bağlanır. Bu port hem programlama hem 5 V besleme için kullanılır. ESP32'nin 5V pini MAX98357A'yı, 3V3 pini ekranı besler. Testler ve demo bu şekilde yapılmıştır.
- Tüm GND'ler ortaktır (ESP32, TFT, MAX98357A, butonlar).

## Pin seçiminin gerekçesi

ESP32-S3'te I2S ve SPI sinyalleri GPIO matrisi üzerinden neredeyse her pine yönlendirilebilir. Aşağıdaki pinlerden kaçınılmıştır:

| Pinler | Neden |
|---|---|
| GPIO19, GPIO20 | Dahili USB (D−/D+). İlk denemede BCLK GPIO20'deyken ses çıkmadı |
| GPIO26–32 | Dahili flash |
| GPIO33–37 | N16R8 modelinde OPI PSRAM |
| GPIO0, 3, 45, 46 | Açılış (strapping) pinleri |
| GPIO48 | Kart üzerindeki RGB LED |

SD kart modülü SPI başlatma komutuna (CMD0) hiçbir hızda yanıt vermediği için devreden çıkarılmış; müzikler 15 MB'lık dahili flash bölümüne (LittleFS) taşınmıştır.
