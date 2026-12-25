# KURO · A seasonal e-paper clock

**[中文](README.md)** · [Privacy and test notes](docs/AUDIT.md)

A black cat watches the blossoms in spring and sits in the snow on winter nights. KURO updates the time once a minute while keeping the illustration still. The clock face leaves out battery and network indicators.

![KURO clock faces across four seasons](docs/seasons.png)

Built for the **Waveshare ESP32-S3-Touch-ePaper-1.54** touch model (SKU 34211) with a 200 × 200 monochrome panel and 8 MiB of flash. This source distribution is based on KURO 3.1.1 and builds with ESP-IDF 5.5.5. The device uses a mix of Chinese and English labels.

**[Download installer ZIP](https://github.com/zhangxuyang0714-create/kuro-epaper-clock/releases/download/v3.1.1/KURO-v3.1.1-install.zip)** · [USB guide](docs/INSTALL.md) · [v3.1.1 Release](https://github.com/zhangxuyang0714-create/kuro-epaper-clock/releases/tag/v3.1.1)

Back up first. The ZIP skips NVS. The separate factory image clears Wi-Fi and other settings.

## Six screens

Photos of a device running KURO 3.1.1 before the public build. Readings are examples.

| ![Clock](docs/photos/clock.jpg) | ![Calendar](docs/photos/calendar.jpg) | ![Year progress](docs/photos/year.jpg) |
| --- | --- |
| ![Daylight](docs/photos/sun.jpg) | ![Room](docs/photos/room.jpg) | ![Status](docs/photos/status.jpg) |

Press **BOOT** to advance and **PWR** to return to the clock. Hold PWR for about two seconds to start shutdown.

| Screen | What it shows |
| --- | --- |
| Clock | 24 scenes across four seasons, three stages and day/night. A full refresh follows 30 partial updates by default to reduce ghosting. |
| Calendar | A monthly grid with today highlighted. |
| Year progress | The fraction of the year that has elapsed. |
| Sunrise and sunset | A local calculation based on date, coordinates and UTC offset. |
| Temperature and humidity | An SHTC3 reading on entry and about every 30 minutes while the page stays open. |
| Device status | Estimated battery level, voltage, alert thresholds, sync status and firmware version. |

![Calendar, solar times, environmental readings and device status](docs/pages.png)

The images use sample data rendered by the firmware. Battery estimates appear in 5% steps. Low-battery protection still uses finer estimates and voltage. The voltage curve cannot measure the remaining capacity in mAh.

## First setup

1. On screen six, tap **热点设置** (hotspot setup) on the left **within eight seconds**. If the touch window closes, leave the page and come back.
2. Connect your phone to the temporary network using the password on the display. Open [192.168.4.1](http://192.168.4.1/) in a browser.
3. Enter your 2.4 GHz Wi-Fi name and password. A blank password preserves the saved one. Expand **时区、日出日落与校时** to set your UTC offset in minutes and approximate city coordinates. Fresh installs default to UTC and zero coordinates.
4. Tap **保存并关闭热点** to save and close the hotspot. Changing the network or time server schedules a sync. For a manual sync, tap **立即校时** on the right using the saved network.

Automatic sync runs every seven days by default, with one retry after about 24 hours. Network sync pauses below 20% battery. **明天重试** means the automatic attempt failed. Saving unchanged settings does not force a retry. Use the manual sync button instead.

## Build and test

Activate ESP-IDF 5.5.5 and run these commands from the repository root.

```sh
idf.py set-target esp32s3
idf.py build
```

Check the board model, 8 MiB flash and [partition layout](partitions.csv). Back up your firmware locally before flashing. The following command replaces the bootloader, partition table and application. Use your own serial port.

```sh
idf.py -p /dev/ttyACM0 flash
```

Existing settings in NVS may survive flashing. Keep device backups, configuration, serial logs and photos showing the hotspot password private.

On Linux, run the host tests with Bash and GCC. The optional preview generator also needs Python 3 and Pillow.

```sh
./tests/run.sh
python3 tools/preview.py
```

## Find your way around

- [Application loop](main/kuro_app.c) handles input, synchronization, display updates and sleep.
- [Board drivers](components/board_bsp) handle the panel, touch controller, RTC, sensors and power.
- [Artwork](components/kuro_assets) and [rendering](components/ui) define the six screens.
- [Maintenance](components/maintenance) handles local setup and network time.

The board driver references the [Waveshare example project](https://github.com/waveshareteam/ESP32-S3-ePaper-1.54). The status labels use rasterized [Noto Sans CJK SC](https://github.com/notofonts/noto-cjk). The [font license](docs/OFL.txt) applies only to the corresponding font material.
