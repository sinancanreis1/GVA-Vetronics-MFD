# Sistem Gereksinimleri Belgesi (SRS) & ISO 26262 İzlenebilirlik Matrisi

**Proje:** `GVA-Vetronics-MFD`  
**Sürüm:** `1.0`  
**Hedef Platform:** Ağır Zırhlı Kara Araçları (Ana Muharebe Tankı / ZMA / TTZA)  
**Referans Standartlar:** NATO NGVA (`STANAG 4754`), DEF STAN 23-009 (GVA), `SAE J1939-21/71/73`, `ISO 15765-2` (ISO-TP), `ISO 14229-1` (UDS), `ISO 26262` (Fonksiyonel Güvenlik), MISRA-C:2012 yönelimli C11.

---

## 1. Fonksiyonel ve Güvenlik Gereksinimleri

### 1.1 Gömülü C11 Protokol Yığını (`libs/can_stack`)
| Gereksinim ID | Tanım | Kritik Seviye |
| :--- | :--- | :---: |
| **REQ-CAN-001** | C11 protokol çekirdeği çalışma zamanında sıfır dinamik bellek tahsisi (`malloc`/`free` yok) ile deterministik çalışmalıdır. | ASIL-C |
| **REQ-CAN-002** | Sistem, standart CANdb++ (`.dbc`) dosyalarını ayrıştırıp Intel (`@1`) ve Motorola (`@0`) bit sıralamaları ile işaretli/işaretsiz fiziksel sinyalleri kodlayıp çözebilmelidir. | ASIL-B |
| **REQ-CAN-003** | Sistem, 29-bit SAE J1939 PGN'lerini (`EEC1`, `ETC2`, `ET1`, `EFL/P1`, `CCVS`, `VEP1`, `DM1`) ve 8 baytı aşan çoklu DTC'ler için J1939-21 **BAM (`TP.CM` + `TP.DT`)** taşıma katmanını (750 ms `T1` zaman aşımı ve sıra denetimiyle) desteklemelidir. | ASIL-B |
| **REQ-CAN-004** | Sistem, `ISO 15765-2` (ISO-TP `SF/FF/FC/CF`) üzerinde `ISO 14229-1` UDS servislerini (`0x10..0x3E`), 3 hatalı denemede kilitlenen `0x27` Seed/Key korumasını ve CRC-32 geri alma korumalı **çift-bankalı Bootloader** yazılım güncellemesini desteklemelidir. | ASIL-C |

### 1.2 CAN HAL, 3-ECU Kümesi ve ISO 26262 Güvenlik (`libs/can_hal`, `libs/ecu_cluster`, `libs/gateway_core`)
| Gereksinim ID | Tanım | Kritik Seviye |
| :--- | :--- | :---: |
| **REQ-HAL-001** | CAN HAL soyutlaması hem 500 kbps deterministik CAN 2.0B en düşük-ID arbitrajlı sanal veri yolunu hem de Gömülü Linux **SocketCAN (`AF_CAN`)** arayüzünü desteklemelidir. | QM / ASIL-B |
| **REQ-HAL-002** | Sistem, CAN trafiğini Vector CANoe `.asc` biçiminde kaydedebilmeli ve kaydedilen dosyayı deterministik olarak tekrar oynatarak aynı güvenlik durumunu üretebilmelidir. | ASIL-B |
| **REQ-SAF-001** | Şanzıman TCU `ETC2` kalp atışının `350 ms` aşılması, motor soğutma suyunun `>= 108°C` olması, motor devri `> 500 RPM` iken yağ basıncının `<= 115 kPa` düşmesi veya 24V hattının `< 21.5 V` inmesi halinde Gateway aracı **`LIMP_HOME`** moduna almalıdır (tork `<= %42`, hız `<= 24 km/s`, vites `<= G2`). | ASIL-C |
| **REQ-SAF-002** | Motor bölmesi yangın alarmında Gateway kilitli (**latched**) **`EMERGENCY_STOP`** moduna geçmeli; yakıt kesilerek motor `0 RPM`'e düşürülmeli ve mürettebat sıfırlaması olmadan çıkmamalıdır. | ASIL-D |
| **REQ-SAF-003** | Gateway, 6 kanallı BIT sağlık bit maskesi (PBIT/CBIT/IBIT) ve önceliklendirilmiş askeri alarm yığını (`WARNING > CAUTION > ADVISORY`) yönetmelidir. | ASIL-B |

### 1.3 NATO NGVA Omurgası & Qt 6 MFD (`libs/ngva_bus`, `apps/mfd_qt`, `apps/vision_node`)
| Gereksinim ID | Tanım | Kritik Seviye |
| :--- | :--- | :---: |
| **REQ-NGVA-001** | NGVA veri yolu, ikili başlık + sıra numarası + zaman damgası + UTF-8 JSON yükü + IEEE 802.3 **CRC-32** doğrulaması ile bozuk paketleri reddetmelidir. | ASIL-B |
| **REQ-NGVA-002** | NGVA UDP geri dönüş gecikmesi yerel ağda ortalama `< 5 ms` olmalı ve mürettebat komutlarıyla canlı ECU arıza enjeksiyonu ile ISO-TP Bootloader tetiklenebilmelidir. | QM / ASIL-B |
| **REQ-MFD-001** | Askeri MFD ekranı `F1–F8` bezel softkey mimarisi, `DAY / NVG / BLK` aydınlatma modları, 360° EO/FLIR/NVG video akışı ve 10 haneli NATO MGRS koordinatı sunmalıdır. | QM |

---

## 2. FMEA (Hata Türleri ve Etkileri Analizi) Özeti

| Alt Sistem | Hata Modu | Tespit Mekanizması | Güvenli Durum (Safe State) |
| :--- | :--- | :--- | :--- |
| Transmission TCU | CAN hattı kopması / donma | Gateway `350 ms` `ETC2` Watchdog | `LIMP_HOME` + `CAUT-TCU-WD` + DTC `0xC10100` |
| Powerpack Soğutma | Aşırı hararet (`>= 108°C`) | `ET1` SPN 110 + DM1 | `LIMP_HOME` (tork `%42`, maks `24 km/s`, `G2`) |
| Powerpack Yağlama | Düşük yağ basıncı (`<= 115 kPa`) | `EFL/P1` SPN 100 + DM1 | `LIMP_HOME` + `CAUT-OIL-P` + DTC `0x000100` |
| 24V Taktik Güç | Akü/Alternatör düşük voltaj | `VEP1` SPN 168 (`< 21.5 V`) | `LIMP_HOME` + `CAUT-24V-BUS` |
| Motor Bölmesi | Yangın algılama | Harici alarm / DM1 SPN `520100` | Kilitli `EMERGENCY_STOP` (yakıt kesme, `0 RPM`, `WARN-FIRE`) |
| ECU Bootloader | Bozuk yazılım imajı yükleme | `0x31 FF01` IEEE 802.3 CRC-32 | NRC `0x72` reddi + **Bank A korunur (Rollback)** |

---

## 3. Gereksinim ↔ V&V Doğrulama İzlenebilirlik Matrisi

| Gereksinim ID | Doğrulama Testi (CTest / E2E) | Yöntem | Durum |
| :--- | :--- | :--- | :---: |
| `REQ-CAN-001` | `VV_P1_008_ZeroHeap_Performance` + `cppcheck` | Statik Analiz & Benchmark | **PASS** |
| `REQ-CAN-002` | `VV_P1_001_DBC_Codec` | Birim Testi (Intel + Motorola BE) | **PASS** |
| `REQ-CAN-003` | `VV_P1_002_J1939_PGNs`, `VV_P1_003_J1939_BAM_MultiFrame` | Birim & Negatif Zaman Aşımı Testi | **PASS** |
| `REQ-CAN-004` | `VV_P1_004` → `VV_P1_007` | ISO-TP + UDS + Bootloader Entegrasyon | **PASS** |
| `REQ-HAL-001` | `VV_P2_001_CAN_Arbitration_SocketCAN` + Ubuntu CI | Arbitraj & Linux SocketCAN Derleme | **PASS** |
| `REQ-HAL-002` | `VV_P2_005_ASC_Record_And_Replay` | Kayıt/Replay Determinizm Testi | **PASS** |
| `REQ-SAF-001` | `VV_P2_002`, `VV_P2_003_ISO26262_TCU_Watchdog_LimpHome` | Kapalı Döngü Çoklu-ECU Testi | **PASS** |
| `REQ-SAF-002/003` | `VV_P2_004_MultiFault_BAM_And_Fire_EStop`, `VV_P2_006` | Çoklu Arıza & Canlı UDS Testi | **PASS** |
| `REQ-NGVA-001/002` | `VV_P3_001` → `VV_P3_004` | UDP Loopback & Canlı Köprü Testi | **PASS** |
| `REQ-MFD-001` | `tests/test_phase4_e2e_mfd.py` + Qt 6 Smoke Test | Uçtan Uca MFD + OpenCV Testi | **PASS** |
