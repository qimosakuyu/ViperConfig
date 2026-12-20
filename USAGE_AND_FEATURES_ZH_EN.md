# ViperConfig 毒蝰 V3 Pro 早期专属纯 C 驱动
# ViperConfig — Dedicated Pure-C Win32 Driver for Razer Viper V3 Pro

## 1. 仓库定位与硬件范围 / Overview & Hardware Scope

- **适用型号 / Supported Models**: Razer Viper V3 Pro（毒蝰 V3 Pro，USB 0x00C0 / 无线 0x00C1）；多型号统一版请优先使用 RazerConfig / Razer Viper V3 Pro (USB 0x00C0 / Wireless 0x00C1); for multi-mouse support, use RazerConfig
- **光学传感器 / Optical Sensor**: Focus Pro 35K Gen-2 (PAW3950)
- **配套仓库 / Companion Repo**: https://github.com/qimosakuyu/ViperFirmwareTools & https://github.com/qimosakuyu/RazerConfig
- **开源协议 / License**: MIT 开源协议（详见 LICENSE） (MIT License (see LICENSE))

## 2. 功能详解（开/关对比 + 专业术语 + 大白话 + English）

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

- **开了有什么用（ON）**: 设为低档（1mm）或开启非对称中止：抬起鼠标复位时传感器更快停止追踪，且放下（Landing）高度可单独设得更低，减少抬鼠二次落点时的准星微跳。
- **关了有什么用（OFF）**: 设为默认/高档或关闭非对称中止：对粗糙布垫、玻璃垫或厚脚贴兼容性最好，不会出现快速扫鼠时突然断触丢帧。
- **专业术语说明**: 调节传感器光学表面检测阈值（Lift-Off / Landing Cut-Off Height）。非对称中止允许抬起停止追踪距离大于落下恢复追踪距离，从而抑制高速抬放复位阶段的伪位移脉冲。
- **大白话说明**: 低 LOD 让鼠标一离开垫子就立刻停住，抬鼠回中不飘准星；但垫子表面纹理特殊或脚贴太厚时，调太低可能断触，关掉非对称或调高一档就稳了。
- **English Guide**: **Low / Asymmetric ON:** Stops tracking immediately on lift and delays re-engagement on landing to prevent cursor jitter during mouse resets. **Default / Asymmetric OFF:** Best surface tolerance for textured pads, glass pads, or thicker skates.

### 2.4 硬件移动同步 / Motion Sync (USB/RF Sync)

- **开了有什么用（ON）**: 开启 Motion Sync：传感器每次采样都对齐 USB/无线轮询节拍，微调和慢速跟枪的轨迹极其平滑均匀，消除采样与回报错位带来的微抖。
- **关了有什么用（OFF）**: 关闭 Motion Sync：传感器按自身自由频率出数，主机来查就直接拿最新值，理论极限延迟可少约半个轮询周期（8000Hz 下仅约 0.06ms，1000Hz 下约 0.5ms）。
- **专业术语说明**: 将光学传感器 SPI 帧采样周期与 USB SOF / 2.4GHz 射频发包时钟锁相，消除采样时钟与轮询时钟不同步导致的拍频抖动（Polling Interval Jitter），代价是引入不超过半个轮询周期的确定性相位等待延迟。
- **大白话说明**: 开了以后传感器踩着电脑节奏交作业，跟枪丝滑不抖；关了就是不等节拍直接抢跑，极客测试延迟略低一点点，但在 2K/4K/8K 回报率下这个延迟差几乎感觉不到，追求稳健跟枪建议开。
- **English Guide**: **ON:** Phase-locks sensor SPI sampling to USB/RF polling intervals, eliminating beat-frequency jitter for ultra-smooth tracking. **OFF:** Runs unsynchronized for ~0.5 poll period lower theoretical latency (0.5ms @ 1kHz, 0.06ms @ 8kHz) with slightly less uniform intervals.

### 2.5 40 脉冲帧同步 / 16K 锁频 / 自由异步 / Frame Sync, 16K Lock & Free Async

- **开了有什么用（ON）**: 开启 Frame Sync（帧同步）或 16K 锁频：通过底层 SPI 寄存器强制传感器内部图像采集帧率与无线/有线回报节拍锁定，或锁死在 16000 FPS 高帧率，消除传感器动态降频带来的手感发飘。
- **关了有什么用（OFF）**: 切回 Free Async（自由异步）或 Stock Reset（恢复原厂）：恢复传感器原厂自适应变频策略，静态或慢速移动时自动降帧省电，无线续航回到官方水平。
- **专业术语说明**: 直接写入光学传感器内部帧率控制与同步寄存器（如 Focus Pro 50K Gen-3 的 24:0x40/0x41/0x46 + 6:0x53 配合 40-pulse 软重训，或 PAW3950 的帧率/同步寄存器组），解除原厂固件为功耗做的动态降帧限制，保证高速甩枪与微调起始阶段维持恒定帧率与零相位漂移。
- **大白话说明**: 原厂鼠标为了省电，你手慢下来时传感器会偷偷降帧，突然甩枪那一瞬间偶尔会有轻微滞后感。开了帧同步或 16K 锁频就是让传感器一直保持满血高帧率待命，急停微调更脆；关了/恢复原厂就更省电。
- **English Guide**: **Frame Sync / 16K Lock ON:** Locks the optical sensor's internal capture rate to the polling cadence (using 40-pulse soft-retrain on Gen-3) or pins it at 16,000 FPS to eliminate dynamic downclocking latency. **Free Async / Stock Reset:** Restores adaptive factory frame-rate scaling for maximum wireless battery life.

### 2.6 直线修正 / Angle Snapping

- **开了有什么用（ON）**: 开启直线修正：传感器内部算法会把接近水平或垂直的轻微手抖拉直，画直线、拉横向爆头线更稳。
- **关了有什么用（OFF）**: 关闭直线修正（FPS 推荐）：100% 输出真实手部微调轨迹，斜向微调和精细跟枪完全不被算法干预。
- **专业术语说明**: 使能光学传感器内部直线预测滤波器（如 Gen-3 寄存器 0:0x56 写入 0x0D，关闭为 0x00），对低幅值正交轴分量施加抑制阈值以拟合水平/垂直直线。
- **大白话说明**: 开了以后系统会帮你把歪一点的横线/竖线强行掰直，适合绘图或只拉纯水平线；但打 FPS 精细跟枪和斜着拉枪时会感觉被吸附发黏，竞技玩家默认关掉。
- **English Guide**: **ON:** Enables on-sensor straight-line prediction (e.g., Gen-3 reg 0:0x56 = 0x0D) to smooth out minor vertical/horizontal wobble. **OFF (Recommended for FPS):** Raw unmodified 1:1 tracking with zero line magnetism.

### 2.7 禁用传感器休眠 / Disable Sensor Rest Mode

- **开了有什么用（ON）**: 开启禁用休眠：传感器永不进入 Rest1/Rest2/Rest3 低功耗降频态，架枪几秒不动再瞬间拉枪零唤醒延迟。
- **关了有什么用（OFF）**: 关闭禁用休眠（原厂默认）：鼠标静止片刻后自动降频休眠，大幅延长无线续航，轻微移动即可唤醒。
- **专业术语说明**: 置位光学传感器休眠禁止标志位（如 Gen-3 寄存器 0:0x40 bit7，或 PAW3950 对应 Run/Rest 控制位），阻止内部状态机从 Run 态切入低帧率 Rest 态，彻底消除静止架点后的首帧唤醒延迟。
- **大白话说明**: 打狙架点不动时，原厂鼠标过一会儿会让传感器打个盹，突然出人拉枪那一下会慢半拍。开了禁用休眠就是让传感器一直瞪大眼睛不睡觉，架枪秒拉最跟手；代价是无线掉电会明显变快。
- **English Guide**: **ON:** Forces the sensor to stay in active Run mode (e.g., Gen-3 reg 0:0x40 bit7), eliminating wake-up lag after holding an angle stationary. **OFF (Stock):** Allows automatic Rest1/2/3 sleep states for much longer wireless battery life.

### 2.8 波纹控制 / Ripple Control

- **开了有什么用（ON）**: 开启波纹控制：对超高 DPI（如 6400+）下的高频光学噪点做平滑滤波，减少光标微小锯齿抖动。
- **关了有什么用（OFF）**: 关闭波纹控制（低中 DPI 推荐）：零滤波延迟，传感器原始位移直接输出，微调最干脆。
- **专业术语说明**: 启用传感器内部高 CPI 平滑滤波器以抑制超高分辨率下的抖动纹波，但会引入少量多帧均值平滑滞后。
- **大白话说明**: 只有你用超高 DPI 光标自己发颤时才需要开；平时用 400/800/1600/3200 DPI 的玩家务必关掉，关了才是最纯粹无延迟的原始手感。
- **English Guide**: **ON:** Smooths high-frequency jitter at very high DPIs (6400+), adding slight smoothing latency. **OFF (Recommended for 400–3200 DPI):** Zero smoothing, raw immediate sensor output.

### 2.9 传感器角度校准 / Sensor Rotation (Angle Tuning)

- **开了有什么用（ON）**: 设置旋转角度（如 -10° 到 +10°）：补偿每个人握鼠标时手腕自然偏斜的角度，让水平扫鼠轨迹真正贴合屏幕水平线。
- **关了有什么用（OFF）**: 设为 0°（原厂默认）：按传感器物理安装方向直接输出坐标。
- **专业术语说明**: 在固件或驱动管线中对原始 (dX, dY) 位移矢量施加二维旋转矩阵变换，修正握姿倾角带来的横向扫动斜率偏差。
- **大白话说明**: 很多人握鼠标其实微微歪着几度，横着拉枪准星会斜着往上或往下飘。调一下角度校准就能把歪掉的拉枪线掰平；习惯原始手感的保持 0 度即可。
- **English Guide**: **Non-Zero Angle:** Applies a 2D rotation correction to raw (dX, dY) motion to compensate for natural wrist tilt. **0° (Off):** Raw physical sensor orientation.

### 2.10 无线休眠与低电量模式 / Wireless Sleep & Low-Power Threshold

- **开了有什么用（ON）**: 设置较短休眠时间与合理低电量阈值：离开电脑时自动省电，电量告急时提醒充电。
- **关了有什么用（OFF）**: 拉长休眠时间或关闭低电降频：避免打游戏暂停间隙突然休眠或低电量时性能被偷偷砍半。
- **专业术语说明**: 配置无线鼠标 MCU 进入深度休眠的空闲超时（分钟）以及触发低电量节电模式的电池百分比阈值。
- **大白话说明**: 管鼠标闲着多久开始睡觉、剩多少电开始省电。打排位怕切出去回个消息鼠标睡着，就把休眠时间拉长点。
- **English Guide**: **Configured:** Balances wireless battery endurance with idle timeout and low-battery alerts. **Extended / High Threshold:** Prevents unintended sleep or power-saving throttling mid-match.

### 2.11 本地配置档与离线自检 / Local Profiles & Offline Diagnostics

- **开了有什么用（ON）**: 使用多套配置档与 --selftest：不同游戏一键切换整套参数，并可随时导出诊断日志排查通信问题。
- **关了有什么用（OFF）**: 单配置即开即用：改完直接关闭软件，零后台常驻进程、零内存占用。
- **专业术语说明**: 纯 Win32 C 单文件架构（约 230KB，无 .NET/Electron/常驻服务），支持本地配置持久化与无硬件离线自检（--selftest --zh / --en）。
- **大白话说明**: 整个驱动就是一个两百多 KB 的小单文件，不装雷云、不开后台服务、不占内存。调完直接关掉就行，也能存几套方案给不同游戏切着用。
- **English Guide**: **Zero-Bloat Standalone EXE (~230 KB):** Pure Win32 C with no background daemon, no telemetry, multi-profile save/load, and built-in offline diagnostics (--selftest).

## 3. 使用说明与安全回滚 / Usage & Safe Rollback Guide

### 中文使用步骤
1. 从本仓库 GitHub Releases 下载最新可执行文件，先核对 SHA-256 校验值。
2. 退出雷云（Razer Synapse）及相关后台服务，避免双驱动争抢 HID 句柄。
3. 双击运行轻量驱动；基础参数（DPI、回报率、LOD、角度校准等）在原厂固件上直接可用；底层 SPI 寄存器 / 帧同步 / 板载持久化需先刷入配套解放固件。
4. 调完参数后可直接关闭窗口，驱动零后台常驻；如需离线自检，可在终端执行 `--selftest --zh` 或 `--selftest --en`。

### English Quick Start
1. Download the latest executable from GitHub Releases and verify its SHA-256 checksum.
2. Exit Razer Synapse and background helper services to prevent HID handle contention.
3. Launch the standalone executable. Standard settings (DPI, polling rate, LOD, rotation) work on stock firmware; low-level SPI tuning, Frame Sync, and Flash persistence require the paired unlocked firmware.
4. Close the window after applying settings—zero background processes remain. Run `--selftest --en` in a terminal for offline verification.

> **验证说明 / Verification Notice**: 所有构建、反汇编/模拟测试及校验均在离线环境完成；未标注实机验证的版本默认 `physical_confirmation: false`，刷机前请务必保留对应官方回滚包。 / All builds, emulation tests, and checksum audits are performed offline; unless explicitly stated otherwise, `physical_confirmation: false`—always keep the stock rollback package on hand.
