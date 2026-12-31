# ViperConfig 毒蝰 V3 Pro 早期专属纯 C 驱动

> **毒蝰 V3 Pro 专用版 / Viper V3 Pro specialist · v1.15.09-r5 正式版** · [版本、校验与适用范围 / Verification](VERIFICATION.md)

> ViperConfig — Dedicated Pure-C Win32 Driver for Razer Viper V3 Pro

## 1. 仓库定位与硬件范围 / Overview & Hardware Scope

- **适用型号 / Supported Models**: Razer Viper V3 Pro（毒蝰 V3 Pro，USB 0x00C0 / 无线 0x00C1）；多型号统一版请优先使用 RazerConfig / Razer Viper V3 Pro (USB 0x00C0 / Wireless 0x00C1); for multi-mouse support, use RazerConfig
- **光学传感器 / Optical Sensor**: Focus Pro 35K Gen-2 (PAW3950)
- **配套仓库 / Companion Repo**: https://github.com/qimosakuyu/ViperV3ProFirmwareTools & https://github.com/qimosakuyu/RazerConfig
- **开源协议 / License**: 自定义非商用与实质二次开发协议（可自用/改 UI/优化底层，严禁商用与原样搬运换皮，详见 LICENSE） / Non-Commercial & Substantive Derivative License (see LICENSE)

## 2. 功能详解（开/关对比 + 专业术语 + 大白话 + English）

> **验证边界 / Evidence boundary:** 以下内容说明配置项的设计意图与协议映射，不是实测效果或兼容性承诺。本仓库本批仅有离线验证，未完成真机功能、延迟、表面兼容性、功耗/续航、睡眠唤醒或断电保持测试。请勿将“开/关有什么用”理解为已测得的性能结论。

### 2.1 回报率 / Polling Rate (125Hz - 8000Hz)

- **开了有什么用（ON）**: 提高回报率（如 2000Hz / 4000Hz / 8000Hz）：鼠标向电脑汇报坐标的间隔缩短（8000Hz 为 0.125ms 一次），高刷显示器下准星拖影与输入抖动更小。
- **关了有什么用（OFF）**: 降低回报率（如 1000Hz / 500Hz）：USB 中断占用与 CPU 唤醒频率大幅下降，无线鼠标续航显著变长，老游戏或弱 CPU 不易掉帧。
- **专业术语说明**: 控制 USB HID 中断端点或 2.4GHz 接收器的轮询周期（1000Hz=1.0ms，4000Hz=0.25ms，8000Hz=0.125ms）。高轮询率可压缩采样与帧提交之间的相位量化误差，但对主机 USB 控制器中断调度和无线射频发射占空比要求更高。
- **大白话说明**: 数字越高，鼠标往电脑传坐标越勤快，高刷屏甩枪更丝滑；但越费电、也更吃 CPU。无线日常 2000Hz/4000Hz 最均衡，1000Hz 最省电稳妥，8000Hz 适合高配高刷硬核 FPS。
- **English Guide**: **Higher (2000Hz–8000Hz):** Shortens USB/RF report intervals down to 0.125ms for lower input jitter on high-refresh monitors, at the cost of higher CPU interrupt load and faster wireless battery drain. **Lower (500Hz–1000Hz):** Maximizes battery life and game compatibility with minimal CPU overhead.

### 2.2 DPI / CPI 档位与独立 X/Y 轴 / DPI Stages & Independent X/Y

- **开了有什么用（ON）**: 启用多档位或独立 X/Y DPI：可一键切换桌面/游戏灵敏度，或分别微调横向（X）与纵向（Y）灵敏度，压枪与横向拉枪手感互不干扰。
- **关了有什么用（OFF）**: 单档位且锁定 X=Y：防误触切档，横纵移动比例严格 1:1，肌肉记忆最稳定。
- **专业术语说明**: 配置光学传感器每英寸计数分辨率（Counts Per Inch）及水平/垂直轴独立缩放寄存器。高原生 DPI（如 1600/3200）配合较低游戏内灵敏度可降低微小位移时的角分辨率量化阶梯感（Pixel Skipping）。
- **大白话说明**: DPI 就是鼠标移一英寸光标走多少格。开独立 X/Y 可以让上下压枪和左右拉枪速度分开调；怕误触切速度就只留 1 个档位、X 和 Y 保持一样。
- **English Guide**: **ON (Multi-Stage / Split X-Y):** Enables quick sensitivity switching and independent horizontal/vertical scaling for recoil control. **OFF (Single Stage, X=Y):** Prevents accidental DPI switches and preserves strict 1:1 muscle memory.

### 2.3 抬鼠高度与非对称中止 / Lift-Off Distance (LOD) & Asymmetric Cut-Off

- **开了有什么用（ON）**: 设为低档（1mm）或开启非对称中止：该设置旨在调整抬起停止追踪与放下恢复追踪的阈值；实际触发高度、表面兼容性及准星微跳变化尚未完成真机验证。
- **关了有什么用（OFF）**: 设为默认/高档或关闭非对称中止：不同鼠垫、脚贴和传感器状态下的兼容性未实测，不保证不会出现断触或丢帧。
- **专业术语说明**: 调节传感器光学表面检测阈值（Lift-Off / Landing Cut-Off Height）。非对称中止允许抬起停止追踪距离大于落下恢复追踪距离，从而抑制高速抬放复位阶段的伪位移脉冲。
- **大白话说明**: 低 LOD 让鼠标一离开垫子就立刻停住，抬鼠回中不飘准星；但垫子表面纹理特殊或脚贴太厚时，调太低可能断触，关掉非对称或调高一档就稳了。
- **English Guide**: **Low / Asymmetric ON:** Intended to adjust lift and landing thresholds. Actual trigger heights and cursor-jitter effects require hardware testing. **Default / Asymmetric OFF:** Surface tolerance is device- and pad-dependent and has not been verified.

### 2.4 硬件移动同步 / Motion Sync (USB/RF Sync)

- **开了有什么用（ON）**: 开启 Motion Sync：设计目标是让传感器采样与 USB/无线轮询节拍对齐；实际同步行为、轨迹平滑度和抖动变化尚未完成真机测量。
- **关了有什么用（OFF）**: 关闭 Motion Sync：传感器按自身自由频率出数。按理想相位模型估算，异步路径可能少约半个轮询周期（8000Hz 约 0.06ms，1000Hz 约 0.5ms）；这不是实测延迟，也不代表端到端延迟会减少相同数值。
- **专业术语说明**: 该配置旨在将光学传感器 SPI 帧采样周期与 USB SOF / 2.4GHz 射频发包时钟对齐，以降低采样时钟与轮询时钟不同步造成的拍频抖动（Polling Interval Jitter）；实际效果和相位等待需真机测量。
- **大白话说明**: 该选项的设计取舍是同步节拍与异步输出；实际跟枪平滑度、延迟差异及不同回报率下的主观感受均未实测，不据此给出竞技场景推荐。
- **English Guide**: **ON:** Intended to phase-align sensor SPI sampling with USB/RF polling intervals; jitter and tracking effects have not been hardware-verified. **OFF:** Theoretical phase estimates are not end-to-end latency measurements.

### 2.5 PAW3950 传感器高帧率预设 / PAW3950 Sensor High-FPS Presets

- **开了有什么用（ON）**: 在 Viper V3 Pro `0B:86` livehook 固件下选择高帧率预设（如 20,000 FPS / 16,000 FPS）：通过底层 SPI 寄存器写入帧率预设请求；是否能锁定实体传感器采集帧率、是否影响动态降频及起步表现，尚未完成真机验证。
- **关了有什么用（OFF）**: 选择原厂预设值；其自适应变频行为、功耗变化和无线续航差异尚未实测，不承诺恢复到任何特定续航水平。
- **专业术语说明**: 通过 `0B:86` 写入 PAW3950 帧率控制寄存器组（`07:0x42` / `06:0x53` / `06:0x62`）；该配置意图是请求目标帧率，是否解除动态降频、能否维持目标采样率以及对功耗的影响，均需实体设备验证。
- **大白话说明**: 该预设意图是请求较高采集帧率；实际帧率、急停手感和功耗/续航变化未实测，切回原厂预设也不构成续航保证。
- **English Guide**: **High-FPS Preset ON:** Writes PAW3950 frame-rate preset values via `0B:86`; actual capture rate, dynamic scaling, latency and battery effects have not been hardware-verified. **Stock Preset:** Selects the stock preset value; runtime behavior remains unverified.

### 2.6 直线修正 / Angle Snapping

- **开了有什么用（ON）**: 开启直线修正：该配置旨在启用传感器直线修正；实际滤波强度、轨迹变化和绘图/游戏效果未实测。
- **关了有什么用（OFF）**: 关闭直线修正（FPS 推荐）：不主动添加该项直线修正，斜向微调和精细跟枪完全不被算法干预。
- **专业术语说明**: 使能光学传感器内部直线预测滤波器（PAW3950 寄存器 0:0x56 写入 0x0D，关闭为 0x00），对低幅值正交轴分量施加抑制阈值以拟合水平/垂直直线。
- **大白话说明**: 该选项可能影响接近水平或垂直方向的轨迹；是否改善绘图、是否让 FPS 微调产生吸附感，取决于实体设备与使用者，尚未测量。
- **English Guide**: **ON:** Requests on-sensor straight-line correction (PAW3950 reg 0:0x56 = 0x0D); actual filtering and tracking effects are unverified. **OFF:** Selects the uncorrected setting; no competitive-performance claim is made.

### 2.7 禁用传感器休眠 / Disable Sensor Rest Mode

- **开了有什么用（ON）**: 开启禁用休眠：该设置旨在请求禁用传感器 Rest 状态；实体设备是否接受、是否仍进入低功耗状态及唤醒延迟变化尚未验证。
- **关了有什么用（OFF）**: 关闭禁用休眠（原厂默认）：原厂模式可能允许传感器进入低功耗状态；具体休眠条件、唤醒行为和续航变化未实测。
- **专业术语说明**: 置位传感器寄存器 `0:0x40` bit 7 的配置请求，意图是影响 Run/Rest 状态转换；是否阻止进入 Rest 状态及首帧唤醒延迟是否变化，需要真机测量。
- **大白话说明**: 传感器静止时的状态转换、唤醒延迟和无线功耗可能随固件/设置变化；本仓库未完成这些场景的真机测量，不能保证“零延迟”或量化续航损失。
- **English Guide**: **ON:** Requests a change to the sensor Run/Rest setting (sensor reg 0:0x40 bit 7); actual state transitions, wake-up latency and battery effects have not been hardware-verified. **OFF (Stock):** Runtime behavior remains device-dependent.

### 2.9 传感器角度校准 / Sensor Rotation (Angle Tuning)

- **开了有什么用（ON）**: 设置旋转角度（如 -10° 到 +10°）：可尝试补偿握鼠时手腕自然偏斜；实际坐标变换、角度精度和屏幕轨迹需真机测量。
- **关了有什么用（OFF）**: 设为 0°（原厂默认）：按传感器物理安装方向直接输出坐标。
- **专业术语说明**: 在固件或驱动管线中对原始 (dX, dY) 位移矢量施加二维旋转矩阵变换，修正握姿倾角带来的横向扫动斜率偏差。
- **大白话说明**: 非零角度可尝试补偿握姿偏斜；是否改善个人轨迹取决于设备和使用者，尚无真机测量结论。
- **English Guide**: **Non-Zero Angle:** Requests a 2D rotation correction to raw (dX, dY) motion; actual coordinate behavior and precision require hardware testing. **0° (Off):** Selects the neutral setting.

### 2.10 无线休眠与低电量模式 / Wireless Sleep & Low-Power Threshold

- **开了有什么用（ON）**: 设置较短休眠时间与合理低电量阈值：离开电脑时自动省电，电量告急时提醒充电。
- **关了有什么用（OFF）**: 拉长休眠时间或调整低电量阈值；实际休眠和低电量策略由设备固件决定，当前未验证其性能或续航效果。
- **专业术语说明**: 配置无线鼠标 MCU 进入深度休眠的空闲超时（秒，0–65535 s）以及触发低电量节电模式的电池百分比阈值。
- **大白话说明**: 管鼠标闲着多久开始睡觉、剩多少电开始省电。打排位怕切出去回个消息鼠标睡着，就把休眠时间拉长点。
- **English Guide**: **Configured:** Adjusts idle timeout and low-battery thresholds; actual sleep and power behavior are device-firmware dependent and unverified.

### 2.11 本地配置档与离线自检 / Local Profiles & Offline Diagnostics

- **开了有什么用（ON）**: 使用多套配置档与 --selftest：不同游戏一键切换整套参数，并可随时导出诊断日志排查通信问题。
- **关了有什么用（OFF）**: 单配置即开即用：改完直接关闭软件，退出后无需保持程序窗口打开。
- **专业术语说明**: 纯 Win32 C 单文件架构（约 237KB，无 .NET/Electron/常驻服务），支持本地配置持久化与无硬件离线自检（--selftest --zh / --en）。
- **大白话说明**: 整个驱动就是一个两百多 KB 的小单文件，日常设置不要求雷云常驻。调完直接关掉就行，也能存几套方案给不同游戏切着用。
- **English Guide**: **Zero-Bloat Standalone EXE (~237 KB):** Pure Win32 C with no background daemon, no telemetry, multi-profile save/load, and built-in offline diagnostics (--selftest).

## 3. 文件核对与使用边界 / Verification and limits

日常调参优先使用 [RazerConfig](https://github.com/qimosakuyu/RazerConfig)，先确认设备型号与连接方式。普通设置不要求更新固件。

本轮未做真机刷写、断电恢复或回滚验收。请勿运行实验更新器。鼠标本体和接收器不是同一目标；不要凭左右位置选择。遇到型号、文件用途或校验值不符，请停止并保留记录。进度到 100% 不是退出指令；以明确完成提示为准，状态不明时不要强关、断电或反复重试。回滚文件不能保证救回失联设备。

For everyday settings use RazerConfig. No physical flashing or recovery was verified in this review. Do not run experimental updaters. Identify the actual target, not a tab position. A matching digest confirms file identity only. A progress percentage is not permission to exit; wait for an explicit completion message. Do not force-close, disconnect, or retry on ambiguous status. Rollback is not guaranteed recovery.
