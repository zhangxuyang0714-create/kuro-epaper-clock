# KURO · 墨水屏猫咪时钟

**[English](README.en.md)** · [隐私与测试记录](docs/AUDIT.md)

KURO 是一台会随季节换画的桌面时钟。黑猫在春天看花，到了冬夜就坐在雪地里。每分钟更新时，墨水屏只改变时间区域的像素，时钟主页不显示电量、网络图标或状态栏。

![春夏秋冬的 KURO 时钟画面](docs/seasons.png)

适用于 **Waveshare ESP32-S3-Touch-ePaper-1.54** 触摸版（SKU 34211），200 × 200 黑白屏，8 MiB Flash。基于 KURO 3.1.1，使用 ESP-IDF 5.5.5 构建。设备界面保留中英文混合设计。

**[下载刷机包 ZIP](https://github.com/zhangxuyang0714-create/kuro-epaper-clock/releases/download/v3.1.1/KURO-v3.1.1-install.zip)** · [刷写说明](docs/INSTALL.md) · [v3.1.1 Release](https://github.com/zhangxuyang0714-create/kuro-epaper-clock/releases/tag/v3.1.1)

请先备份。ZIP 分件刷写跳过 NVS。单独下载的 factory 合并镜像会清除 Wi-Fi 等设置。

## 六个页面

以下为原设备运行 KURO 3.1.1 时的实拍，读数仅作示例。

| ![时钟](docs/photos/clock.jpg) | ![月历](docs/photos/calendar.jpg) | ![年度进度](docs/photos/year.jpg) |
| --- | --- |
| ![日出日落](docs/photos/sun.jpg) | ![温湿度](docs/photos/room.jpg) | ![设备状态](docs/photos/status.jpg) |

短按 **BOOT** 循环翻页，短按 **PWR** 回到时钟。长按 PWR 约两秒进入关机流程。

| 页面 | 功能 |
| --- | --- |
| 时钟 | 四季、三个阶段、昼夜两种画面，共 24 幅。默认局刷 30 次后全刷一次，减少残影 |
| 月历 | 按星期排列日期，标出今天 |
| 年度进度 | 显示今年已经过去的比例 |
| 日出日落 | 用日期、经纬度和 UTC 时差在本地计算 |
| 温湿度 | 进入页面时读取 SHTC3，停留期间约每半小时更新 |
| 设备状态 | 查看估算电量、电池电压、低电提醒、校时状态和固件版本 |

![月历、日出日落、温湿度和设备状态示例](docs/pages.png)

预览图由固件绘图代码使用示例数据生成。电量按 5% 分档显示，低电保护仍使用细分估值和电压。电量来自电压曲线，无法据此精确计算剩余毫安时。

## 首次配置

1. 用 BOOT 翻到第六页，**8 秒内**点左侧「热点设置」。超时后重新进入此页即可。
2. 手机连接屏幕上的临时热点，使用屏幕显示的密码。在浏览器打开 [192.168.4.1](http://192.168.4.1/)。
3. 填入家中 2.4 GHz Wi-Fi 的网络名和密码。密码留空会保留原密码。展开「时区、日出日落与校时」，填入 UTC 时差（分钟）和所在城市的大致经纬度。新设备默认使用 UTC 和零坐标。
4. 点「保存并关闭热点」。网络或时间服务器改变后，设备会自行尝试联网校时。以后可直接点右侧「立即校时」，不必再连热点。

正常情况下每 7 天自动校时一次，失败后约 24 小时重试一次。电量低于 20% 时暂停联网校时。「明天重试」只说明自动校时没完成。重新提交完全相同的设置不会强制重试，请使用「立即校时」。

## 编译与验证

先激活 ESP-IDF 5.5.5 环境，在仓库根目录执行以下命令。

```sh
idf.py set-target esp32s3
idf.py build
```

刷写前核对具体板型、8 MiB Flash 和 [分区表](partitions.csv)，并在本地备份原固件。完整刷写会替换启动程序、分区表和应用。将示例串口替换为本机实际端口。

```sh
idf.py -p /dev/ttyACM0 flash
```

已有设备的 NVS 设置可能保留。请勿把设备备份、配置、串口记录或含热点密码的照片上传到公开仓库。

在 Linux 上可用 Bash 和 GCC 运行下面的测试。预览图工具另需 Python 3 和 Pillow。

```sh
./tests/run.sh
python3 tools/preview.py
```

## 代码入口

- [主循环](main/kuro_app.c) 处理按键、校时、刷新与休眠。
- [硬件驱动](components/board_bsp) 控制屏幕、触摸、RTC、传感器和电源。
- [画面资源](components/kuro_assets) 与 [绘图代码](components/ui) 定义六个页面。
- [维护页面](components/maintenance) 负责本地配置和网络校时。

硬件实现参考 [Waveshare 示例工程](https://github.com/waveshareteam/ESP32-S3-ePaper-1.54)。状态页中文字由 [Noto Sans CJK SC](https://github.com/notofonts/noto-cjk) 生成，[字体许可](docs/OFL.txt) 仅适用于相应字体材料。
