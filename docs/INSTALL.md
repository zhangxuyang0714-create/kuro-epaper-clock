# KURO v3.1.1 · USB 安装 / USB installation

仅适用微雪 **ESP32-S3-Touch-ePaper-1.54，SKU 34211，8 MiB**。不要用于 4 MiB、非触摸版、开启安全启动或闪存加密的设备。先备份原固件，备份可能包含密码，请私下保管。

Only for **Waveshare ESP32-S3-Touch-ePaper-1.54, SKU 34211, 8 MiB**. Skip 4 MiB, non-touch, secure boot and encrypted flash devices. Back up first. Keep backups private as they may contain credentials.

## ZIP · 推荐 / Recommended

解压 KURO-v3.1.1-install.zip，在解压目录打开终端。用 USB 数据线连接并唤醒设备，关闭串口监视器。使用 Python 3，按系统把 python 换成 py 或 python3。将 COM5 换为实际端口，例如 /dev/ttyACM0 或 /dev/cu.usbmodem101。

Extract KURO-v3.1.1-install.zip and open a terminal there. Wake the device, connect a USB data cable and close serial monitors. Use Python 3 (py or python3 where appropriate). Replace COM5 with your port.

```sh
python flash.py --check
python -m pip install "esptool>=4.8,<5"
python -m serial.tools.list_ports
python flash.py --port COM5
```

脚本核对文件、芯片和容量，无法识别具体板型。确认型号后输入 KURO。写入时不要断电。连接失败时按住 BOOT 并复位，松开 BOOT 后重新检查端口。完成后如未自动启动，请复位。

The script checks files, chip and capacity. Verify the board model yourself and type KURO. Keep power connected. If connection fails, hold BOOT during reset, release BOOT and check the port again. Reset after writing if needed.

| 文件 / File | 地址 / Offset |
| --- | --- |
| bootloader.bin | 0x0 |
| partition-table.bin | 0x8000 |
| kuro_clock.bin | 0x10000 |

脚本替换这三部分，跳过 0x9000–0xFFFF。同分区布局可能保留设置。其他布局可能丢失数据。
The script replaces these three parts and skips 0x9000–0xFFFF. Matching layouts may retain settings. Other layouts may lose data.

## 单文件 / Single image

仅供全新安装。用刷写工具将单独下载的 KURO-v3.1.1-factory.bin 写入 **0x0**。**会清空 NVS 中的 Wi-Fi 和其他设置**。无需再刷分件。此文件是 KURO 安装镜像，并非微雪原厂备份。

Clean installs only. Write the separate KURO-v3.1.1-factory.bin at **0x0** with a flashing tool. **This clears NVS including Wi-Fi settings.** No other files needed. This installs KURO and does not restore vendor firmware.

## 首次启动 / First boot

按 BOOT 到第六页，8 秒内点「热点设置」。连接屏幕显示的热点，打开 http://192.168.4.1/ 配置 2.4 GHz Wi-Fi、UTC 时差（分钟）和城市大致坐标。新装时区和坐标默认均为零。保存后可点「立即校时」。低于 20% 电量时暂停联网校时。

Press BOOT to reach page six. Tap the left button within eight seconds. Join the hotspot shown on screen and visit http://192.168.4.1/ to set 2.4 GHz Wi-Fi, UTC offset in minutes and approximate city coordinates. Offset and coordinates default to zero. Save and tap the right button for manual sync. Network time sync pauses below 20% battery.
