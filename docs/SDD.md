# Yazılım Tasarım ve Mimari Belgesi (SDD)

**Proje:** `GVA-Vetronics-MFD`  
**Sürüm:** `1.0`

---

## 1. Katmanlı Sistem Mimarisi

```mermaid
flowchart TB
    subgraph L1["Alt Katman: CAN 2.0B (500 kbps · 50 Hz)"]
        PP["Powerpack ECU (SA 0x00)<br/>1500 HP · EEC1/ET1/EFL/CCVS/BAM"]
        TCU["Transmission TCU (SA 0x03)<br/>6-Speed · ETC2 10Hz Heartbeat"]
        BMS["24V Tactical BMS (SA 0x27)<br/>MIL-STD-1275 · VEP1 5Hz"]
        HAL["CAN HAL<br/>Linux SocketCAN / VirtualCanBus 29-bit Arbitration"]
        PP --> HAL
        TCU --> HAL
        BMS --> HAL
    end

    subgraph L2["Orta Katman: Merkezi Vetronics Ağ Geçidi (C11 + C++20)"]
        C11["Sıfır-Heap C11 Yığını<br/>DBC · J1939+BAM · ISO-TP · UDS+Bootloader"]
        GW["VetronicsGateway<br/>ISO 26262 Failsafe · BIT · Alarm Yığını"]
        ASC["Vector .asc Logger / Replayer"]
        HAL <--> GW
        C11 <--> GW
        HAL --> ASC
    end

    subgraph L3["Üst Katman: NATO NGVA (STANAG 4754 · UDP 47540/47541 · 20 Hz)"]
        NGVA["NgvaGatewayBridge<br/>İkili Başlık + JSON + CRC-32"]
        MFD["Qt 6 / QML Askeri MFD<br/>F1-F8 Bezel · DAY/NVG/BLK · UDS/HIL"]
        EO["360° EO/IR Vision & MGRS<br/>OpenCV EO/FLIR/NVG + 36T TL MGRS"]
        GW <--> NGVA
        NGVA <--> MFD
        EO --> MFD
    end
```

---

## 2. Temel Tasarım Kararları

### 2.1 Sıfır Dinamik Bellek Tahsisli C11 Protokol Yığını (`libs/can_stack`)
- Gerçek zamanlı gömülü ECU ortamlarında bellek parçalanmasını (heap fragmentation) ve öngörülemeyen gecikmeleri önlemek için tüm yapılar (`vet_dbc_db_t`, `vet_j1939_bam_tx_t`, `vet_j1939_bam_rx_t`, `vet_isotp_link_t`, `vet_uds_server_t`) sabit üst sınırlarla derleme zamanında boyutlandırılmıştır.
- Tüm C11 başlıkları `extern "C"` korumasıyla C++20 katmanına doğrudan bağlanır ve `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wdouble-promotion` + `cppcheck` altında 0 uyarı ile derlenir.

### 2.2 ISO 26262 Fonksiyonel Güvenlik Durum Makinesi
```mermaid
stateDiagram-v2
    [*] --> NORMAL
    NORMAL --> LIMP_HOME : TCU Watchdog > 350ms\nveya Coolant >= 108C\nveya Oil <= 115kPa\nveya Bus < 21.5V
    LIMP_HOME --> NORMAL : Tum kosullar nominal
    NORMAL --> EMERGENCY_STOP : Motor Bolmesi Yangin Alarmi
    LIMP_HOME --> EMERGENCY_STOP : Motor Bolmesi Yangin Alarmi
    EMERGENCY_STOP --> NORMAL : Yangin sondu + Murettebat Reset Latch
```

### 2.3 Çift-Bankalı (Dual-Bank) UDS Bootloader Tasarımı
- Yazılım güncellemesi doğrudan aktif çalışan banka üzerine yazılmaz; `0x31 01 FF 00` ile **staging** tamponu silinir, `0x34 / 0x36 / 0x37` ile 256 baytlık bloklar halinde ISO-TP üzerinden aktarılır.
- `0x31 01 FF 01` doğrulamasında beklenen **IEEE 802.3 CRC-32** hesaplananla uyuşmazsa sistem `NRC 0x72` (`GeneralProgrammingFailure`) döner ve aktif bankayı değiştirmeden güvenli geri alma (**rollback**) uygular.

### 2.4 Çoklu Süreç İzolasyonu (C++20 Gateway ↔ Qt 6 MFD)
- Ağ geçidi (`vetronics_gateway.exe --ngva-live`) kendi sürecinde `50 Hz` deterministik CAN çevrimini yürütür ve `20 Hz` NGVA UDP paketleri yayınlar.
- Qt 6/QML MFD ekranı (`apps/mfd_qt/mfd_app.py`) arayüz çizimi ve OpenCV EO/IR görüntü işleme yükünü ağ geçidinden tamamen izole tutar; arayüz kapansa veya yeniden başlasa dahi araç güvenlik kontrol döngüsü kesintiye uğramaz.
