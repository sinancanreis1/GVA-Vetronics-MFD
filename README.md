# GVA-Vetronics-MFD — Zırhlı Kara Araçları İçin GVA / NATO NGVA (STANAG 4754) Vetronics Omurgası, Linux SocketCAN/J1939 Ağ Geçidi ve Qt 6 Çok Fonksiyonlu Ekran (MFD)

[![CI](https://github.com/sinancanreis1/GVA-Vetronics-MFD/actions/workflows/ci.yml/badge.svg)](https://github.com/sinancanreis1/GVA-Vetronics-MFD/actions/workflows/ci.yml)
[![C11](https://img.shields.io/badge/Embedded%20Protocol%20Stack-C11%20Zero--Alloc-00599C?style=flat-square&logo=c)](https://en.cppreference.com/w/c)
[![C++20](https://img.shields.io/badge/Vetronics%20Core-C%2B%2B20-00599C?style=flat-square&logo=cplusplus)](https://isocpp.org/)
[![Qt 6](https://img.shields.io/badge/Military%20HMI-Qt%206%20%2F%20QML%20MFD-41CD52?style=flat-square&logo=qt)](https://www.qt.io/)
[![NATO NGVA](https://img.shields.io/badge/Standard-NATO%20NGVA%20(STANAG%204754)-1F4E79?style=flat-square)](#mimari)
[![CAN](https://img.shields.io/badge/Vehicle%20Bus-SocketCAN%20%7C%20J1939%20%7C%20ISO--TP%20%7C%20UDS-2EA44F?style=flat-square)](#protokol-ve-standartlar)
[![Static Analysis](https://img.shields.io/badge/Static%20Analysis-cppcheck%20%7C%20Strict%20Warnings-D97706?style=flat-square)](#kalite-ve-doğrulama)
[![Build](https://img.shields.io/badge/Build-CMake%20%2B%20Ninja%20%2B%20CTest-064F8C?style=flat-square)](https://cmake.org/)

**NGVA-Vetronics-MFD**, modern paletli ve tekerlekli zırhlı kara araçları (Ana Muharebe Tankı / ZMA / TTZA sınıfı) için geliştirilen; **Gömülü Linux / Cross-Platform C++20 Vetronics Ağ Geçidi**, **sıfır dinamik bellekli (MISRA-C odaklı) C11 SAE J1939 / ISO-TP / UDS protokol yığını**, **NATO NGVA (STANAG 4754) veri dağıtım omurgası**, **360° EO/IR durumsal farkındalık düğümü** ve **Qt 6 (QML) Askeri Çok Fonksiyonlu Ekran (MFD)** mimarisinden oluşan uçtan uca bir araç elektroniği (Vetronics) platformudur.

---

## Neden Bu Proje?

Gerçek zırhlı araçlarda motor/şanzıman/güç dağıtım birimleri **CAN 2.0B (SAE J1939 / UDS)** hattında çalışırken; komutan, sürücü ve nişancı ekranları (MFD), 360° çevre gözetleme kameraları ve görev bilgisayarı **Ethernet tabanlı açık mimari (NATO NGVA / Pub-Sub DDS)** üzerinden haberleşir.

**NGVA-Vetronics-MFD**, bu iki dünyayı tarayıcı tabanlı demolar yerine gerçek gömülü/masaüstü araç elektroniği teknolojileriyle (**C11 + C++20 + Linux SocketCAN + `.dbc` + ISO-TP + UDP/NGVA Pub-Sub + Qt 6 QML MFD**) bir araya getirir.

---

## Sistem Mimarisi

```text
+---------------------------------------------------------------------------------+
|                         ALT SİSTEMLER — CAN 2.0B (500 kbps)                     |
|  +------------------+   +------------------+   +------------------+             |
|  | Powerpack ECU    |   | Transmission TCU |   | 24V Tactical BMS |             |
|  | SA: 0x00 (1500HP)|   | SA: 0x03 (6-Spd) |   | SA: 0x27 (PDU)   |             |
|  +--------+---------+   +--------+---------+   +--------+---------+             |
|           |                      |                      |                       |
|  =========+======================+======================+=====================  |
|    CAN HAL: Linux SocketCAN (vcan0 / can0)  |  Deterministic Virtual CAN Bus    |
+---------------------------------------+-----------------------------------------+
                                        |  DBC + SAE J1939 (TP/BAM) + ISO-TP + UDS
                                        v
+---------------------------------------------------------------------------------+
|                VETRONICS CENTRAL GATEWAY (C11 Stack + C++20 Core)               |
|  - Zero-Heap C11 J1939 / ISO 15765-2 (ISO-TP) / ISO 14229 (UDS + Bootloader)    |
|  - CANdb++ (.dbc) Sinyal Çözümleyici & CAN Log Kayıt/Tekrar Oynatma (.asc)      |
|  - ISO 26262 Fonksiyonel Güvenlik (Heartbeat Watchdog, Limp-Home, E-Stop)       |
|  - PBIT / CBIT / IBIT Sağlık İzleme ve Alarm Önceliklendirme Motoru             |
+---------------------------------------+-----------------------------------------+
                                        |  NATO NGVA (STANAG 4754) Pub/Sub Bus
                                        |  (UDP Multicast / Ethernet Backbone)
             +--------------------------+--------------------------+
             |                                                     |
             v                                                     v
+------------------------------------+        +-----------------------------------+
| 360° EO/IR Vision & MGRS Node      |        | MILITARY MFD — Qt 6 / QML         |
| (C++ / Python OpenCV + ONNX)       |        | (Komutan / Sürücü Ekranı)         |
| - EO / Termal (FLIR) / NVG Modları |------->| - Fiziksel Bezel Softkeys (F1-F8) |
| - Araç / Engel / Tehdit Tespiti    | NGVA   | - Gündüz / NVG / Blackout Modları |
| - Kerteriz + NATO MGRS İşaretleme  | Track  | - Powerpack, Mobilite, BIT, UDS   |
+------------------------------------+        | - Warning / Caution / Advisory    |
                                              +-----------------------------------+
```

---

## Temel Mühendislik Yetkinlikleri ve Standartlar

### 1. Gömülü C11 Protokol Yığını (`libs/can_stack/`)
- **Sıfır Dinamik Bellek Tahsisi (Zero-Heap / MISRA-C Odaklı):** `malloc`/`free` kullanmadan sabit boyutlu tamponlar, deterministik çalışma süresi ve sıkı derleyici bayrakları (`-Wall -Wextra -Wpedantic -Wconversion -Wshadow`).
- **CANdb++ (`.dbc`) Sinyal Motoru:** Standart `.dbc` tanımlarından Intel (Little-Endian) ve Motorola (Big-Endian) bit-seviyesi sinyal kodlama/çözümleme.
- **SAE J1939 + Transport Protocol (BAM):** `EEC1`, `ETC2`, `ET1`, `EFL/P1`, `CCVS`, `VEP1`, `DM1` ve 8 bayttan büyük çoklu arıza listeleri için **J1939 TP.CM (BAM) / TP.DT** çoklu çerçeve birleştirme.
- **ISO 15765-2 (ISO-TP):** Çoklu çerçeve veri aktarımı (`Single Frame`, `First Frame`, `Flow Control`, `Consecutive Frame`).
- **ISO 14229 (UDS) + ECU Bootloader Simülasyonu:** `0x10` Session, `0x22/0x2E` Read/Write DID, `0x27` Seed/Key SecurityAccess, `0x19/0x14` DTC okuma/silme, `0x31` RoutineControl (IBIT Self-Test), `0x34/0x36/0x37` CRC32 doğrulamalı firmware güncelleme akışı.

### 2. Platformdan Bağımsız CAN HAL & Linux SocketCAN (`libs/can_hal/`)
- **Gömülü Linux SocketCAN:** Gerçek `AF_CAN` / `SOCK_RAW` desteğiyle `vcan0` (sanal test hattı) ve fiziksel `can0` (PCAN / CANable / USB-CAN) uyumluluğu.
- **Deterministik Sanal CAN 2.0B Bus:** Windows ve Linux üzerinde ek donanım olmadan 29-bit en düşük ID arbitrajı, hat yükü (%) ölçümü ve `.asc` / `candump` log kayıt & tekrar oynatma (replay).

### 3. NATO NGVA (STANAG 4754) Veri Omurgası (`libs/ngva_bus/`)
- Zırhlı araç alt sistemlerini standart konular (topics) altında toplayan dağıtık **Pub/Sub** veri modeli:
  - `ngva/powerpack/state` · `ngva/mobility/chassis` · `ngva/health/bit`
  - `ngva/alarms/active` · `ngva/nav/mgrs` · `ngva/eo/tracks` · `ngva/crew/command`
- Çoklu süreç (multi-process) UDP Multicast haberleşme, sıralı paket takibi ve uçtan uca gecikme / jitter telemetrisi.

### 4. Askeri Çok Fonksiyonlu Ekran — Qt 6 / QML MFD (`apps/mfd_qt/`)
- Tarayıcı değil, gerçek zırhlı araç ekranı (MFD) ergonomisinde **Qt 6 / QML** masaüstü/gömülü arayüzü:
  - **Bezel Softkey Mimarisi (`F1`–`F8`):** `PWRPK`, `MOBIL`, `360° EO`, `NAV/MGRS`, `BIT/UDS`, `CAN LOG`, `TEST/FAULT`, `DAY/NVG/BLK`.
  - **Görüntüleme Modları:** Gündüz (High-Contrast), Gece Görüş Uyumlu (**NVG Green**) ve Karartma (**Blackout**).
  - **Standart Askeri Alarm Yığını:** Önceliklendirilmiş `WARNING` (Kırmızı), `CAUTION` (Amber), `ADVISORY` (Camgöbeği) bildirimleri ve sesli/görsel onay (ACK) akışı.

### 5. 360° EO/IR Durumsal Farkındalık ve MGRS Düğümü (`apps/vision_node/`)
- Canlı kamera, kayıtlı taktik video veya sentetik FLIR/EO test akışı üzerinde gerçek zamanlı nesne/engel/tehdit tespiti (OpenCV / ONNX).
- Tespit edilen hedeflerin kerteriz, mesafe ve **10 haneli NATO MGRS** koordinatlarıyla doğrudan NGVA veri yoluna yayınlanması.

---

## Planlanan Dizin Yapısı

```text
GVA-Vetronics-MFD/
├── CMakeLists.txt
├── .github/workflows/ci.yml        # Linux + Windows Build, CTest V&V & cppcheck CI
├── config/
│   └── armored_vehicle.dbc         # Powerpack, TCU, BMS & Chassis CANdb++ tanımı
├── libs/
│   ├── can_stack/                  # Sıfır-heap C11: DBC, J1939 (+BAM), ISO-TP, UDS
│   ├── can_hal/                    # Linux SocketCAN + Deterministic Virtual CAN Bus
│   └── ngva_bus/                   # NATO NGVA (STANAG 4754) Veri Modeli & Pub/Sub
├── apps/
│   ├── ecu_cluster/                # Powerpack (1500 HP), TCU, 24V BMS & Fault Injector
│   ├── vetronics_gateway/          # CAN <-> NGVA Ağ Geçidi, ISO 26262 Failsafe & BIT
│   ├── vision_node/                # 360° EO/IR Kamera İşleme & MGRS Hedef Yayını
│   └── mfd_qt/                     # Qt 6 / QML Askeri Çok Fonksiyonlu Ekran (MFD)
├── tests/                          # CTest Birim, Protokol ve Entegrasyon V&V Paketi
└── docs/
    ├── SRS.md                      # Sistem Gereksinimleri & ISO 26262 Güvenlik Matrisi
    ├── SDD.md                      # Yazılım Mimari ve Tasarım Belgesi
    └── ICD.md                      # Arayüz Kontrol Belgesi (J1939 / ISO-TP / UDS / NGVA)
```

---

## Kalite ve Doğrulama

- **Derleme Güvenliği:** C11 ve C++20 hedeflerinde `-Wall -Wextra -Wpedantic -Wconversion -Wshadow`.
- **Statik Analiz:** `cppcheck` ile bellek, taşma ve tanımsız davranış denetimi.
- **V&V Test Otomasyonu:** CTest tabanlı gereksinim-izlenebilir (SRS ↔ Test ID) birim ve entegrasyon testleri.
- **CI/CD:** GitHub Actions üzerinde hem **Ubuntu Linux (SocketCAN derlemesi + cppcheck + CTest)** hem de **Windows (MinGW-W64 + CTest)** otomatik doğrulama.

---

## Geliştirme Yol Haritası

- [x] **Faz 1 — Temel C11 Protokol Yığını & DBC:** Sıfır-heap J1939 + TP/BAM, ISO-TP (ISO 15765-2), UDS (`0x10/0x11/0x14/0x19/0x22/0x27/0x2E/0x31/0x34/0x36/0x37/0x3E`), `.dbc` (Intel/Motorola) çözümleyici, `cppcheck` (0 uyarı) ve **8/8 CTest V&V** paketi.
- [x] **Faz 2 — CAN HAL & Vetronics Gateway:** Linux SocketCAN + deterministik 500 kbps sanal CAN 2.0B veriyolu (en düşük ID arbitrajı), 3 ECU simülatörü (`Powerpack 1500 HP`, `TCU`, `24V BMS`), ISO 26262 failsafe (`LIMP_HOME` / `EMERGENCY_STOP`), PBIT/CBIT/IBIT, alarm yığını, Vector `.asc` kayıt/replay ve **6/6 Faz 2 CTest** (toplam **14/14 PASS**).
- [x] **Faz 3 — NATO NGVA Pub/Sub Omurgası:** STANAG 4754 uyumlu ikili+CRC32 çerçeveli UDP Pub/Sub veri modeli (`libs/ngva_bus`), CAN ↔ NGVA canlı köprüsü (`--ngva-live`, port `47540/47541`) ve **4/4 Faz 3 CTest** (ortalama **`4.9 µs`** geri dönüş gecikmesi, 0 kayıp).
- [x] **Faz 4 — Qt 6 / QML Askeri MFD & 360° EO/IR Düğümü:** `F1–F8` bezel softkey'li Qt 6/QML ekranı (`DAY / NVG / BLK` modları), Powerpack RPM/24V, Motorola BE yapay ufuk, canlı CAN Hex Sniffer, UDS/Bootloader konsolu, HIL arıza enjeksiyonu, 360° EO/FLIR/NVG OpenCV kamera + NATO MGRS düğümü ve `start_gva_mfd.ps1` başlatıcısı.
- [x] **Faz 5 — Dokümantasyon & CI/CD:** [docs/SRS.md](docs/SRS.md), [docs/SDD.md](docs/SDD.md), [docs/ICD.md](docs/ICD.md) mühendislik belgeleri ve **Ubuntu Linux (SocketCAN + cppcheck + E2E) & Windows MinGW-W64** GitHub Actions CI/CD hattı (`.github/workflows/ci.yml`).

---

## Kurulum ve Derleme (Hedef Komutlar)

```powershell
# 1. C11 / C++20 Çekirdek ve Gateway Derleme
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build

# 2. V&V Doğrulama Testleri (CTest)
ctest --test-dir build --output-on-failure

# 3. Statik Analiz (cppcheck)
cppcheck --std=c11 --enable=warning,style,performance,portability --error-exitcode=1 -I libs/can_stack/include libs/can_stack/src
# 4. Canlı Qt 6 / QML Askeri MFD + C++20 NGVA Gateway Başlatma
python -m pip install -r requirements.txt
python .\apps\mfd_qt\mfd_app.py
# (veya PowerShell ile: powershell -ExecutionPolicy Bypass -File .\start_gva_mfd.ps1)
# F1-F8 bezel tuşları: PWRPK, MOBIL, 360° EO/IR, BIT/UDS, FAULTS, ALARMS, DAY/NVG/BLK, ACK
```

---

## Teknik Dokümantasyon
- [Sistem Gereksinimleri, FMEA & ISO 26262 İzlenebilirlik Matrisi (docs/SRS.md)](docs/SRS.md)
- [Yazılım Mimari ve Tasarım Belgesi (docs/SDD.md)](docs/SDD.md)
- [Arayüz Kontrol Belgesi — CAN / J1939 / ISO-TP / UDS / NGVA (docs/ICD.md)](docs/ICD.md)

---

## Doğrulama ve Ölçüm Sonuçları (Faz 1 → Faz 4)

| Bileşen / Test | Kapsam | Sonuç |
| :--- | :--- | :--- |
| **CTest V&V (`VV_P1_001` → `VV_P3_004`)** | DBC, J1939+BAM, ISO-TP, UDS Bootloader, CAN Arbitraj, 3-ECU, ISO 26262 Watchdog/E-Stop, `.asc` Replay, NGVA UDP Pub/Sub | **18 / 18 PASS (%100)** (`0.42 s`) |
| **NATO NGVA UDP Pub/Sub Gecikme** | 200 ikili+CRC32 paket loopback (`47540/47541`) | **Ort. `4.89 µs` · Maks `156 µs` · 0 kayıp** |
| **Dual-Bank UDS Bootloader (29-bit ISO-TP)** | 600 B imaj, hatalı CRC geri alma + geçerli CRC32 banka değişimi | **244 CAN çerçevesi · PASS** |
| **8 sn Çoklu-ECU Görev Profili & `.asc` Replay** | 500 kbps sanal CAN arbitrajı, TCU dropout → Limp-Home, BAM 2-DTC, Yangın → E-Stop | **909 CAN çerçevesi · %3.41 hat yükü · Birebir Replay** |
| **Deterministik Çekirdek Benchmark** | 100.000× (J1939 Encode + DBC Decode + CRC32, sıfır heap) | **`5.6 ms` (`~56 ns/çerçeve`)** |
| **Qt 6 / QML Askeri MFD + C++20 Gateway** | `PySide6 6.12` QML + OpenCV EO/FLIR/NVG + canlı NGVA UDP bağlantısı | **0 QML uyarısı · Canlı Doğrulandı** |
| **Statik Analiz (`cppcheck` + sıkı GCC bayrakları)** | `libs/can_stack`, `libs/can_hal`, `libs/ecu_cluster`, `libs/gateway_core`, `libs/ngva_bus`, `apps/vetronics_gateway` | **0 hata · 0 uyarı** |

---

## Lisans

Bu proje portföy ve mühendislik gösterimi amacıyla MIT Lisansı altında paylaşılmaktadır.
