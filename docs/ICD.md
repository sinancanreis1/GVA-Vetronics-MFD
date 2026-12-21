# Arayüz Kontrol Belgesi (ICD) — CAN 2.0B / J1939 / ISO-TP / UDS / NGVA

**Proje:** `GVA-Vetronics-MFD`  
**Sürüm:** `1.0`

---

## 1. CAN 2.0B Araç Veri Yolu Tanımları (`500 kbps`, `config/armored_vehicle.dbc`)

| CAN ID (29-bit) | DBC ID | Mesaj | PGN | Verici (SA) | Periyot | Sinyal Örnekleri & Byte Sırası |
| :--- | :---: | :--- | :---: | :--- | :---: | :--- |
| `0x0CF00400` | `2364539904` | `EEC1` | `61444` | Powerpack (`0x00`) | `20 ms` | `EngineSpeedRpm` (`24\|16@1+`, `0.125`), `ActualEngTorquePct` (`16\|8@1+`, `-125`) |
| `0x18F00503` | `2565866755` | `ETC2` | `61445` | TCU (`0x03`) | `100 ms` | `CurrentGear` (`24\|8@1+`, `-125`), `ActualGearRatio` (`8\|16@1+`, `0.001`) |
| `0x18FEEE00` | `2566843904` | `ET1` | `65262` | Powerpack (`0x00`) | `200 ms` | `EngineCoolantTempC` (`0\|8@1+`, `-40`), `EngineOilTempC` (`16\|16@1+`, `0.03125, -273`) |
| `0x18FEEF00` | `2566844160` | `EFL_P1` | `65263` | Powerpack (`0x00`) | `100 ms` | `EngineOilPressureKpa` (`24\|8@1+`, `4`), `CoolantLevelPct` (`56\|8@1+`, `0.4`) |
| `0x18FEF100` | `2566844672` | `CCVS` | `65265` | Powerpack (`0x00`) | `50 ms` | `WheelBasedVehicleSpeedKmh` (`8\|16@1+`, `1/256`), `BrakeSwitch` |
| `0x18FEF727` | `2566846247` | `VEP1` | `65271` | Tactical BMS (`0x27`) | `200 ms` | `ElectricalPotentialV` (`32\|16@1+`, `0.05`), `NetBatteryCurrentA` (`0\|8@1+`, `-125`) |
| `0x18FF1021` | `2566852641` | `CHASSIS_SAFETY` | `65296` | Gateway (`0x21`) | `50 ms` | `FireAlarmActive` (`@1+`), `SafetyOperatingMode` (`@1+`), **`HullPitchDeg_BE` (`31\|12@0-`)**, **`HullRollDeg_BE` (`47\|12@0-`)** |

### 1.1 SAE J1939-21 Çoklu Çerçeve BAM (`DM1` > 1 DTC)
- **`TP.CM_BAM` (`PGN 60416`, `DA=0xFF`):** `[0]=32 (BAM)`, `[1..2]=Toplam Uzunluk (LE)`, `[3]=Paket Sayısı`, `[4]=0xFF`, `[5..7]=Hedef PGN (0xFECA = DM1)`.
- **`TP.DT` (`PGN 60160`, `DA=0xFF`):** `[0]=Sıra No (1..N)`, `[1..7]=Yük Baytları (eksik baytlar 0xFF)`. Maksimum çerçeveler arası zaman aşımı `T1 = 750 ms`.

---

## 2. Diagnostik Katmanı — ISO 15765-2 (ISO-TP) & ISO 14229-1 (UDS)

- **Fiziksel 29-bit CAN ID'leri:** İstek (Tester → Gateway) `0x18DA21F1`, Yanıt (Gateway → Tester) `0x18DAF121`.
- **ISO-TP Parametreleri:** Maksimum yük `1024 B`, dolgu baytı `0xCC`, `N_Bs = 1000 ms`, `N_Cr = 1000 ms`.

| SID | Servis | Alt Fonksiyon / DID / RID | Güvenlik / Oturum Gereksinimi |
| :---: | :--- | :--- | :--- |
| `0x10` | DiagnosticSessionControl | `0x01` Default, `0x02` Programming, `0x03` Extended | Her zaman açık (`S3 = 5 s`) |
| `0x11` | ECUReset | `0x01` HardReset, `0x03` SoftReset | Her zaman açık |
| `0x19` | ReadDTCInformation | `0x01` Count, `0x02` List by StatusMask | Her zaman açık |
| `0x14` | ClearDiagnosticInformation | Group `0xFFFFFF` | `0x27` Kilit Açık |
| `0x22` | ReadDataByIdentifier | `0x0100` Telemetri, `0x0101` Güvenlik, `0x0102` Bootloader, `0x0200` Hız Limiti, `0xF18C` Seri, `0xF190` VIN, `0xF195` SW | Her zaman açık |
| `0x27` | SecurityAccess | `0x01` RequestSeed, `0x02` SendKey (`3` hatada NRC `0x36`) | Non-Default Oturum |
| `0x2E` | WriteDataByIdentifier | `0x0200` Hız Limiti (`10..90 km/s`), `0xF190` VIN | Non-Default + `0x27` Açık |
| `0x31` | RoutineControl (`0x01`) | `0x0201` IBIT Self-Test, `0xFF00` Erase Staging, `0xFF01` CRC32 Verify & Bank Swap | `0xFF00/0xFF01`: Programming + `0x27` Açık |
| `0x34/36/37` | Bootloader Transfer | `ALFID=0x44`, Maks blok `256 B`, Staging maks `4096 B` | Programming + `0x27` Açık + Silinmiş |
| `0x3E` | TesterPresent | `0x00` / `0x80` (yanıt bastırma) | Her zaman açık |

---

## 3. NATO NGVA (STANAG 4754) İkili UDP Çerçeve Formatı

- **Portlar:** Gateway → MFD Telemetri `UDP 47540`, MFD → Gateway Mürettebat Komutu `UDP 47541`.

| Ofset (Bayt) | Boyut | Tip (Big-Endian) | Alan | Açıklama |
| :---: | :---: | :--- | :--- | :--- |
| `0` | `4` | `uint32` | `magic` | Sabit `0x4E475641` (`"NGVA"`) |
| `4` | `2` | `uint16` | `version` | Protokol sürümü (`1`) |
| `6` | `2` | `uint16` | `topic_id` | `0x01FF` Telemetri Paketi, `0x0301` Mürettebat Komutu |
| `8` | `4` | `uint32` | `seq` | Artan paket sıra numarası (kayıp/boşluk tespiti) |
| `12` | `8` | `uint64` | `timestamp_us` | Monotonik mikro-saniye zaman damgası |
| `20` | `2` | `uint16` | `payload_len` | UTF-8 JSON yük uzunluğu (`N` bayt) |
| `22` | `N` | `bytes` | `payload` | JSON veri yükü |
| `22 + N` | `4` | `uint32` | `crc32` | `[0 .. 22+N-1]` üzerinden IEEE 802.3 CRC-32 |
