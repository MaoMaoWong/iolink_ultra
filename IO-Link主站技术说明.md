# IO-Link 主站技术说明

> 主控 STM32F072CBT6，收发器 MAX14824，从站 SICK DT35-B15251。裸机（无 RTOS），Keil MDK AC5。
> 固件目录 `iolink_ultra/`。写于 2026-11-28。覆盖分层、协议、链路、ISDU、CAN 上报与诊断。

---

## 一、整体架构

```
┌──────────────────────────────────────────────────────────────┐
│  IolinkApp_Init / IolinkApp_Tick (@ main 的 while(1) 里轮询)   │
│                                                              │
│  ┌────────────┐  ┌────────────┐  ┌────────────┐              │
│  │iolink_app  │  │iolink_     │  │iolink_isdu │  ← App 层     │
│  │实例/调度   │  │master      │  │参数读写     │              │
│  │回调/恢复   │  │状态机/唤醒 │  │            │              │
│  └─────┬──────┘  └─────┬──────┘  └─────┬──────┘              │
│        │               │               │                     │
│  ┌─────┴──────┐  ┌─────┴──────┐  ┌─────┴──────┐              │
│  │dt35        │  │iolink_frame│  │iolink_cks  │  ← 协议封装   │
│  │DT35 索引   │  │组帧/解析   │  │6bit 校验   │              │
│  └────────────┘  └────────────┘  └────────────┘              │
│                                                              │
│  ┌────────────┐  ┌────────────┐  ┌────────────┐              │
│  │iolink_phy  │  │max14824    │  │can_link    │  ← Bsp/Link   │
│  │C/Q 收发    │  │寄存器/模式 │  │CAN 上报    │              │
│  └────────────┘  └────────────┘  └────────────┘              │
└──────────────────────────────────────────────────────────────┘


### 分层职责

下表按**代码实际行为**填写，「边界」一栏是这一层**允许**做什么，`⚠` 标的是目前还没做到的。

| 层 | 文件 | 职责 | 边界 | 实际 |
|---|---|---|---|---|
| App | `iolink_app.c/.h` | 全局实例、HAL 回调转发、主循环调度、掉线恢复调度、距离单位检查 | 只调度，不碰寄存器 | ✅ 只调初始化 API |
| App | `iolink_master.c/.h` | 唤醒建链、周期事务、状态机、重试、周期统计 | 不做字节级收发 | ⚠ **直接操作 GPIO 和 MAX14824 寄存器**（唤醒序列） |
| App | `iolink_isdu.c/.h` | ISDU 分段收发、轮询、校验 | 阻塞，只能在主循环调 | ✅ 经 `Master_Transact` 收发 |
| App | `dt35.c/.h` | DT35 的 ISDU 索引封装 | 只调 `ISDU_Write8` | ✅ |
| Protocol | `iolink_frame.c/.h` | M-sequence 组帧/解析 | 纯字节处理，不碰硬件 | ✅ 零 HAL 依赖 |
| Protocol | `iolink_cks.c/.h` | 6bit 校验折叠 | 纯函数 | ✅ |
| Protocol | `iolink_types.h` | 共用类型、通道/类型枚举 | 与硬件无关 | ✅ |
| Bsp | `iolink_phy.c/.h` | C/Q 线收发、TXEN 控制、波特率、逐字节接收 | 只管 C/Q 线，不认识协议 | ✅ |
| Bsp | `max14824.c/.h` | 寄存器读写、SPI 时序、IRQ 标志、SDCI 配置 | 只管芯片，不碰 UART | ✅ |
| Link | `can_link.c/.h` | CAN 初始化、打包、发送 | 与 IO-Link 解耦 | ✅ |
| Config | `board.h` | 引脚映射 | 只在这里映射一次 | ✅ |
| Config | `iolink_config.h` | 周期、超时、重试、波特率 | 全项目参数总闸 | ✅ |

### ⚠ 已知的分层越界：唤醒序列

`Master_Wakeup()` 里有这段：

```c
HAL_GPIO_WritePin(IOLINK_TX_PORT, IOLINK_TX_PIN, GPIO_PIN_SET);   // 拉 TXC
HAL_GPIO_WritePin(MAX_WUEN_PORT, MAX_WUEN_PIN, GPIO_PIN_SET);     // WUEN 高
IolinkPhy_DelayUs(2000u);
HAL_GPIO_WritePin(MAX_WUEN_PORT, MAX_WUEN_PIN, GPIO_PIN_RESET);   // WUEN 低
(void)Max14824_WriteReg(MAX_REG_CQCONFIG, ...);                   // 写芯片寄存器
```

App 层直接动了 GPIO 和 MAX14824 寄存器。**这是目前唯一一处越界**，也是上面那张表里「不做字节级收发」这句话站不住的原因。

唤醒序列是实测调通的，改动需要重新烧录验证，所以暂时按现状记录、没动。正确的拆法是把这段下沉：

```
Max14824_GenerateWakeupPulse()   ← WUEN 脉冲 + CQConfig 配置（放 max14824.c）
IolinkPhy_SetTxc(uint8_t level)  ← TXC 电平（放 iolink_phy.c）
```

`Master_Wakeup()` 里只留调用。

### 头文件对外接口

只有 `iolink_app.h` 是给外部用的，`main.c` 实际只调前两个：

| 头文件 | 对外接口 | 说明 |
|---|---|---|
| `iolink_app.h` | `IolinkApp_Init`、`IolinkApp_Tick` | `main.c` 唯一调用方 |
| | `IolinkApp_IsOperate`、`GetPd`、`GetPdValid` | 应用层查询接口，也可不用 |
| `iolink_master.h` | `Master_Init/Process/Recover/Transact/StatsReset` | 给 `iolink_app.c`、`iolink_isdu.c` |
| `iolink_isdu.h` | `ISDU_Write8`、`ISDU_Read` | 给 `dt35.c`、`iolink_app.c` |
| `dt35.h` | 6 个 `DT35_Set*` | 目前只用 `SetResolution` |
| `iolink_phy.h` | `Init/SetBaud/RxArm/TxStart/Abort/DelayUs/SetEventCallback` | 给 Master、ISDU |
| `max14824.h` | `Init/WriteReg/ReadReg/ReadStatus/SetSdci/OnIrq`、`Enable/DisableWakeupGen`、`TakeIrq` | 给 App、Master、Phy |
| `can_link.h` | `CanLink_Init`、`CanLink_SendPd` | 给 `iolink_app.c` |
| `iolink_frame.h` | `IOLINK_Frame_BuildReq`、`ParseRsp` | 给 Master |
| `iolink_cks.h` | `IOLINK_Cks6`、`Cks6Octets` | 给 frame |

`readme.md` 里规划的 `Debug/` 层目前还没用上，诊断量放在各自的模块里（见第七节）。

### 命名约定

所有 IO-Link 相关标识符统一用 `iolink` 作为前缀，**不再使用 `IL_` / `Iol_` / `IOL_` 这类缩写**：

| 位置 | 前缀 | 示例 |
|---|---|---|
| 文件名 | `iolink_` | `iolink_frame.c`、`iolink_phy.h` |
| 类型 | `IOLINK_` / `IolinkPhy_` | `IOLINK_Status_TypeDef`、`IolinkPhy_Event_TypeDef` |
| 函数 | `IolinkPhy_` / `IolinkApp_` / `IOLINK_` | `IolinkPhy_TxStart`、`IOLINK_Frame_BuildReq` |
| 宏 | `IOLINK_` | `IOLINK_CYCLE_MS`、`IOLINK_DE_PIN` |
| 枚举值 | `IOLINK_` | `IOLINK_OK`、`IOLINK_CH_ISDU` |

**不套用这个前缀的**（它们不是 iolink 的缩写，是各自的专有名词）：

| 前缀 | 归属 | 示例 |
|---|---|---|
| `Max14824_` | 收发器芯片型号 | `Max14824_Init`、`MAX_REG_CQCONFIG` |
| `Master_` | 数据链路层概念 | `Master_TypeDef`、`Master_Process` |
| `DT35_` | 传感器型号 | `DT35_SetResolution` |
| `CanLink_` | CAN 链路 | `CanLink_SendPd` |

### 数据流

```
DT35 → C/Q 线 → USART3 → iolink_phy ──► iolink_frame 解析 ──► iolink_master
                                                              │
                                          ┌───────────────────┴──────────┐
                                          ▼                              ▼
                                   iolink_app.OnPd                g_master_stats
                                          │                       （周期统计）
                                          ▼
                                     can_link → CAN 0x061
```

---

## 二、硬件与物理层

### 2.1 引脚映射

全部映射集中在 `User/Config/board.h`，上层只用 `MAX_xxx` / `IOLINK_xxx`。

| 网络名 | MCU 引脚 | MAX14824 引脚 | 用途 |
|---|---|---|---|
| SPI1_NSS | PA4 | CS#(6) | SPI 片选，软件控制 |
| SPI1_SCK/MISO/MOSI | PA5/PA6/PA7 | SCK/SDO/SDI | 寄存器访问 |
| WUEN | PB5 | WUEN(15) | 唤醒极性生成使能 |
| LI | PB4 | LI(17) | 24V DI 电平输出（反相） |
| UV | PB3 | UV(18) | 欠压指示（开漏，高有效） |
| EXTI6 | PB6 | IRQ#(4) | 低有效中断，下降沿 |
| USART3_TX | PB10 | TXC(12) | UART 发送 |
| USART3_RX | PB11 | RX(14) | UART 接收 |
| USART3_RTS | PB14 | TXEN(13) | 驱动器使能（**软件控制**） |

### 2.2 SPI1（寄存器访问）

`Core/Src/spi.c`：Master / 2LINES / **16BIT** / CPOL=0 / CPHA=1Edge / NSS 软件 / 预分频 128。

48 MHz ÷ 128 = **375 kHz**。一帧 16 bit 一次发完（命令字节 + 数据字节），中间不松 CS：

```c
cmd = (write ? 0x00 : 0x80) | ((dev & 0x0F) << 2) | (reg & 0x03);
```

`Max14824_Init()` 写完 `CQConfig` 会**回读自检**，读不回 `0x50` 就返回 `MAX_ERR_SPI`。

> ⚠ PA5/PA6/PA7 必须保持 SPI1 复用功能。历史上有人把它们改成普通 GPIO 再去用硬件 SPI，
> 结果读回全 0，误判成"硬件 SPI 不可用"。

### 2.3 USART3（C/Q 线）

`Core/Src/usart.c`：38400 / **9bit + 偶校验（= 8E1）** / 1 停止位 / Mode TX_RX。

- **发送**：`HAL_UART_Transmit`，发送前后由软件控制 TXEN(PB14)
- **接收**：逐字节 `HAL_UART_Receive`，超时 2ms/字节
- **TXEN 不用硬件 DE**：CubeMX 那套 `HAL_RS485Ex_Init` 的 DEAT 只有约 8 µs，
  驱动器来不及在起始位前打开会削掉起始位。代码里把 `USART_CR3_DEM` 清掉，
  PB14 拿回普通 GPIO，手动预置 100 µs。

### 2.4 电平极性

| 信号 | 关系 |
|---|---|
| C/Q ↔ TXC | **同相**，空闲高、起始位低（标准 UART） |
| C/Q ↔ RX | **同相**，PB11 高 = C/Q 高，不需要取反 |
| TXEN | 高 = 驱动器接管总线，低 = 释放 |

> 极性的判定踩过坑：用 `C/QDEn=1`（强制推挽、驱动器常开）测出来的极性是**反的**，
> 和实际工作模式 `0x50 + TXEN` 不一样。同一颗芯片的两条内部通路，测特性必须在最终工况下测。

> 曾经有 `IolinkPhy_LineLow()` / `LineLowFast()` 用来读 C/Q 电平，但全工程没有调用方，
> 已删除（commit `a38cedf`）。需要时可以从 git 历史取回。

### 2.5 时基

TIM3 配成 **1 MHz 自由计数**（PSC=48-1, ARR=65535），16 位，65.5 ms 回绕。
`IolinkPhy_DelayUs()` 和周期统计都用它。

---

## 三、协议层

### 3.1 M-sequence 帧格式

```
MC  = R/W(bit7) | 通道(bit6:5) | 地址(bit4:0)
CKT = M-sequence 类型(bit7:6) | 6bit 校验(bit5:0)
```

| 操作 | 请求 | 应答 |
|---|---|---|
| Type 0 读 | `MC + CKT` (2B) | `OD + CKS` (2B) |
| Type 0 写 | `MC + CKT + OD` (3B) | `CKS` (1B) |
| Type 2 读 | `MC + CKT` (2B) | `OD + PD0 + PD1 + CKS` (4B) |
| Type 2 写 | `MC + CKT + OD` (3B) | `PD0 + PD1 + CKS` (3B) |

通道：`0=Process`、`1=Page`、`2=Diag`、`3=ISDU`。

### 3.2 校验

- 种子 `0x52`
- 请求：`cks6(SEED ^ MC ^ CKT类型位 ^ [OD])`，结果填进 CKT 的 bit5:0
- 应答：`cks6(SEED ^ OD ^ PD... ^ (CKS & 0xC0))`，与 `CKS & 0x3F` 比对

折叠规则（`iolink_cks.c`）：

```
bit5 = b7^b5^b3^b1    bit4 = b6^b4^b2^b0    bit3 = b7^b6
bit2 = b5^b4          bit1 = b3^b2          bit0 = b1^b0
```

### 3.3 CKS 的位含义

| 位 | 含义 |
|---|---|
| bit7 | Event（1 = 有事件） |
| bit6 | PD 无效标志（**1 = 无效**，`pd_valid` 要取反） |
| bit5:0 | 校验值 |

### 3.4 周期读过程数据（实际用的那一条）

```
MC  = 0x80 | (3 << 5) | 0x11 = 0xF1     Read / ISDU 通道 / 地址 0x11(Idle_1)
CKT = 0x80 | cks6(0x52 ^ 0xF1 ^ 0x80) = 0x94
```

发 `F1 94`，设备回 4 字节 `OD PD0 PD1 CKS`，`PD = (PD0 << 8) | PD1`（**大端**）。

> 这个组合是照 `D:\LIMITI\IO_Link_Master\MDK-ARM\io-link-master-dl\iolink_master_dl.c`
> 的 `dl_read_type_2_2` 来的，那边实测能读出距离。

---

## 四、数据链路层

### 4.1 状态机

```
        Master_Init()
  OFF ─────────────────► OPERATE
   ▲                        │
   │                        │ 单帧失败 → 重试(max 2) → err_count++
   │                        │ err_count ≥ 10
   │                        ▼
   └──── Master_Stop    LINK_LOST
                            │ 每 100ms
                            ▼
                     Master_Recover()
                    fallback 0x5A → Wakeup
                            │
                            └──► OPERATE
```

### 4.2 周期读

`Master_Process` 每轮主循环调用一次。`IOLINK_CYCLE_MS = 3`，但受 HAL tick 1ms 粒度限制，
实际周期稳定在 **4 ms（250 Hz）**（见 7.3）。

### 4.3 唤醒序列（`Master_Wakeup`）

1. `IolinkPhy_SetBaud(38400)` —— COM2
2. `CQConfig = 0x50`（PushPull | HiSlew），TXEN=1，TXC=1
3. WUEN 高 **2 ms** → 低 → 等 400 µs
4. 读一次 `Status`（约 100 µs 的 SPI 事务）——给设备时间从唤醒脉冲切到接收模式
5. 发 `A2 00`（Read / Page / addr 2 / Type 0），收 `OD + CKS`（2 字节）
6. **写 `Page 0 / addr 0 / OD = 0x99`** —— IO-Link 1.1 的 MasterCommand「启动完成」

> 第 6 步不做的话设备会停在 STARTUP，过程数据不刷新。

### 4.4 掉线恢复（`Master_Recover`）

```
fallback 写 0x5A（Page 0 / addr 0） → 等 10ms → Master_Wakeup()
```

---

## 五、ISDU（I-Service）

### 5.1 服务码

| 用途 | 值 | 组成 |
|---|---|---|
| 8 位索引写请求 | `0x14` | Service(1) << 4 \| 4 字节 |
| 8 位索引读请求 | `0x93` | Service(9) << 4 \| 3 字节 |
| 写正应答 | `0x52` | Service(5) << 4 \| 2 字节 |
| 读正应答 | `0xD3` | Service(13) << 4 \| 3 字节 |
| 忙 | `0x01` | — |

流控（放在 MC 的地址字段）：`Start=0x10`、`Idle_1=0x11`、`Abort=0x1F`。

### 5.2 读流程

```
写(Start, 0x93) → 写(0x01, index) → 写(0x02, CHKPDU)
→ 轮询读(Start) 直到不再返回 0x01
→ 读(0x01..0x0N) 取数据 → 读 CHKPDU → 异或校验
```

读应答的低半字节 = Service + Data + CHKPDU 的总字节数，数据长度 = 低半字节 − 2。

### 5.3 写流程

```
写(Start, 0x14) → 写(0x01, index) → 写(0x02, data) → 写(0x03, CHKPDU)
→ 轮询读(Start) 期望 0x52 → 再读(0x01) 期望 0x52
```

**CHKPDU = Service ^ Index ^ Data**，不带 0x52 种子。

### 5.4 ⚠ 写路径的两个坑（已实测确认）

1. **写成功之后，紧接的那一次事务必定失败** —— 设备队列里会留一个没被消费的应答字节，
   把下一个事务顶错位（表现为读请求拿回了写的 `0x52`）。再下一次就恢复正常。
2. **写返回的错误码不可信** —— 报了 `IL_ERR_DEVICE` 的那次，值其实已经写进去了。

所以写参数的唯一可靠判据是**回读确认**。`ISDU_Write8` 失败时会发一次 Abort(0x1F)
把设备状态机拉回 Idle，上层（如 `IolinkApp_CheckResolution`）再靠"写→回读→不符重写"收敛。

### 5.5 DT35 索引用到的那些

| Index | 名称 | 说明 |
|---|---|---|
| `0x02` | 恢复出厂参数 | 写 130 |
| `0x10` | Vendor Name | 64 字节字符串 |
| `0x15` | Serial Number | 16 字节 |
| `0x40` | Output Rate | 2^n × 2 ms，0~8 |
| `0x43` | Filter Depth | 1=OFF / 2 / 4 / 8 / 16 |
| `0x44` | Laser on/off | 0=off 1=on |
| `0x53` | Process Data Structure | 默认 **3** = 纯 16 位距离 |
| `0x67` | Response Time | 0=Expert … 5=Super-fast |
| `0x69` | Process Data Resolution | 0=0.1mm / **1=1mm（出厂默认）** / 2=10mm |

---

## 六、过程数据与 CAN 上报

### 6.1 DT35 过程数据

- PD 长度 **2 字节**
- `Index 0x53` 默认 3 → **整个 16 位都是距离，没有状态位**
- `Index 0x69` 默认 1（1mm），本项目初始化时设为 **0（0.1mm）**

```
距离(mm) = (PD0 << 8 | PD1) × 0.1
```

量程 50 mm … 12000 mm。注意 0.1mm 分辨率下 16 位只能表达到 **6553.5 mm**，超了会溢出。
MinCycleTime = 2.3 ms。

### 6.2 CAN 帧

**标准帧 `0x061`，DLC 3**：

```
data[0] = 距离低字节
data[1] = 距离高字节
data[2] = 有效位（1=有效）
```

500 kbit/s（Prescaler=6, BS1=13TQ, BS2=2TQ，48MHz ÷ (6×16) = 500k）。
`AutoBusOff=ENABLE`、`AutoRetransmission=ENABLE`。

发送前检查两件事，避免总线没节点应答时挂死：

```c
if (ESR & CAN_ESR_BOFF) return false;              // 已 bus-off
if (HAL_CAN_GetTxMailboxesFreeLevel(&hcan) == 0)   // 邮箱满
    return false;
```

### 6.3 距离单位守护

`IolApp_CheckResolution()` 在进 OPERATE 后读一次 `Index 0x69`：

| 读到的值 | 处理 |
|---|---|
| `0`（0.1mm） | 直接用 |
| 其它 | 说明传感器被换过或恢复出厂，才尝试写一次（写完回读确认，最多 4 轮） |
| 读/写都失败 | `s_res_ok = false`，CAN 的 valid 位强制置 0 |

**正常情况只读不写**——这个参数存在传感器里、掉电不丢，重复写只会把 ISDU 状态机搞乱。

---

## 七、诊断

### 7.1 周期统计（常驻）

`iolink_master.c` 里的 `g_master_stats`，记录相邻两次成功出帧的间隔：

```c
typedef struct{
    uint32_t cycle_cnt;      // 已记录间隔数
    uint32_t cycle_sum_us;   // 总和，除以次数得均值
    uint16_t cycle_min_us;
    uint16_t cycle_max_us;
    uint32_t fail_cnt;       // 事务失败（重试用尽才计）
    uint32_t retry_cnt;      // 重试次数
    uint16_t hist[64];       // 每档 100µs，超上限并入最后一档
}Master_Stats_TypeDef;
```

时间基准是 TIM3 的 1 MHz 计数，一次记录只多几条指令。

用 `tools/iolink_stats.py` 读，它按 `iolink_master.h` 里的字段顺序解析，
所以**改了 `Master_Stats_TypeDef` 的成员顺序就要同步改脚本**（偏移定义在脚本顶部的 `OFF_*` 常量）。

判读基线：均值约 4000 µs（250 Hz），最小/最大落在 3.9~4.1 ms 之间，失败和重试都是 0。
出现 5 ms 以上的档位说明固件真的被拖慢了。

### 7.2 联调脚本（`tools/`）

| 脚本 | 需要 | 用途 |
|---|---|---|
| `iolink_stats.py` | 调试口 | 读 `g_master_stats`，判断出帧节奏 |
| `iolink_stability.py` | PCAN | 长跑监听 `0x061`，统计丢帧/无效帧/漂移 |
| `can_gap_hist.py` | PCAN | 用驱动硬件时间戳分辨真假掉帧 |

```bash
python tools/iolink_stats.py              # 读一次
python tools/iolink_stats.py --reset      # 清零后重新积累
python tools/iolink_stability.py --minutes 30
```

### 7.3 实测基线

| 指标 | 值 |
|---|---|
| 出帧周期 | 均值 **4000.0 µs**，最小 3923 µs，最大 ~4099 µs |
| 出帧频率 | **250.00 Hz** |
| 事务失败 / 重试 | 0 / 0 |
| 30 分钟长跑 | 449,991 帧，**有效帧 100%**，无丢帧、无静默 |
| 距离稳定性 | 均值 3226.8，标准差 4.48（**0.45 mm**），极差 4.00 mm |

> 用 PCAN 抓包时会看到"最大间隔 16 ms"，那是接收端批量收报（一次吐 4 帧）造成的假象。
> 固件内部统计显示间隔从未超过 4.1 ms。

---

## 八、配置速查

全部在 `User/Config/iolink_config.h`：

| 要改什么 | 宏 | 默认值 |
|---|---|---|
| 发包周期 | `IOLINK_CYCLE_MS` | 3（实际受 HAL tick 影响为 4ms） |
| 发送超时 | `IOLINK_TX_TIMEOUT_MS` | 5 ms |
| 接收超时 | `IOLINK_RX_TIMEOUT_MS` | 10 ms |
| 事务截止 | `IOLINK_TXN_DEADLINE_MS` | 10 ms |
| 最大重试 | `IOLINK_MAX_RETRIES` | 2 |
| 断链阈值 | `IOLINK_ERROR_THRESHOLD` | 10 |
| 恢复等待 | `IOLINK_RECOVER_DELAY_MS` | 100 ms |
| COM2 波特率 | `IOLINK_BAUD_COM2` | 38400 |
| CAN 报文 ID | `IOLINK_CAN_PD_ID` | `0x061` |

其余：`board.h` 改引脚，`max14824.c` 改 SPI 时序，`iolink_phy.c` 改 UART 超时。

---

## 九、编译与烧录

```bash
# 编译
cd "D:/2027Robocon/iolink_ultra/iolink_ultra/MDK-ARM"
"E:/Keli5/UV4/UV4.exe" -b iolink_ultra.uvprojx -j0 -o build_cli.log

# 烧录
cd iolink_ultra
pyocd flash -t stm32f072cbtx --format hex iolink_ultra.hex

# 读运行状态（地址从 map 查 s_master）
pyocd commander -t stm32f072cbtx -c "read8 <s_master+4> 1"
```

分支约定：`main` 开发，`release` 发行，两者内容一致时才推 release。

---

## 十、已知限制

| # | 问题 | 影响 | 现状 |
|---|---|---|---|
| 1 | ISDU 写会留残留应答字节 | 写完之后下一次事务必失败 | 靠"写→回读→重写"兜住，根治需要逻辑分析仪抓时序 |
| 2 | 板子没有传感器供电控制脚 | 链路掉线后软件拉不回来 | 必须**手动给 DT35 断电重上电**；长期建议硬件加可控 24V |
| 3 | `IOLINK_CYCLE_MS=3` 实际跑 4ms | 达不到 3ms 周期 | HAL tick 是 1ms 粒度；要更快得换成 TIM3 微秒调度 |
| 4 | `readme.md` 规划的 `Debug/` 层未使用 | 诊断代码分散在各模块 | 影响不大，暂不整理 |
| 5 | 0.1mm 分辨率下 16 位上限 6553.5mm | 超过会溢出 | 测远距离需把 `0x69` 改成 1（1mm） |
| 6 | **唤醒序列在 App 层直接操作 GPIO/寄存器** | 分层不干净，改唤醒逻辑要翻两个模块 | 见第一节「已知的分层越界」，拆法已写明，未动手 |
| 7 | 唤醒没做 CQ 电平分支 | DT35 能唤起，换从站可能失效 | 参考实现在 `dl_wake_up` 里先读 CQ 电平分两支，我们直接发唤醒帧 |
| 8 | 唤醒帧用 COM2 而非 COM3 | 不符合 IO-Link 规范 | DT35 接受，暂未改 |

---

## 十一、参考资料

| 资料 | 位置 |
|---|---|
| MAX14824 数据手册 | `D:/QDownload/.../MAX14824GTG+_规格书.pdf` |
| DT35 数据手册 | `D:/LIMITI/dataSheet_DT35-B15251_1057652_zh.pdf` |
| DT35 IODD 总览 | `D:/LIMITI/technical_information_iodd_overview_v1.1_dt35_dl35_v2.2.0_en_im0115711.pdf` |
| **验证过的 DL 层参考实现** | `D:/LIMITI/IO_Link_Master/MDK-ARM/io-link-master-dl/iolink_master_dl.c` |
| 位模拟参考固件 | `D:/QDownload/IO-Link_位模拟固件_参考实现/` |
| 仓库 | https://github.com/MaoMaoWong/iolink_ultra |
