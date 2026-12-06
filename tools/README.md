# tools

联调用的旁路脚本，不参与固件编译。三个都需要 `python-can` 或 `pyocd`。

| 脚本 | 需要 | 用途 |
|---|---|---|
| `iolink_stats.py` | 调试口 | 读固件里的 `g_master_stats`：出帧间隔分布、失败/重试次数 |
| `iolink_stability.py` | PCAN | 长时间监听 `0x61x`（默认 `0x612`），统计丢帧/无效帧/测量值漂移 |
| `can_gap_hist.py` | PCAN | 用驱动硬件时间戳做帧间隔直方图，分辨真假掉帧 |

## iolink_stats.py

最常用的一个。不需要 CAN，只要调试口接着，读固件自己累计的统计量。

```bash
python tools/iolink_stats.py              # 读一次
python tools/iolink_stats.py --reset      # 清零后重新积累 2 秒再读
python tools/iolink_stats.py -w 10        # 每秒读一次，共 10 次
```

判读：正常板子上均值约 4000us（250Hz）、最小最大在 3.9~4.1ms 之间、
失败和重试都是 0。如果出现 5ms 以上的档位，说明固件真的被拖慢了。

注意：`iolink_stats.py` 走调试口，不涉及 CAN ID；下面两个抓包脚本默认
监听板号 2 的 `0x612`，换板子时用 `--id 0x611` / `--id 0x613` 指定。

## iolink_stability.py

长跑测试，结果写到 `tools/results/can_stab_<时间戳>/`。

```bash
python tools/iolink_stability.py --minutes 30
python tools/iolink_stability.py --probe        # 3 秒验证帧率和解析
python tools/iolink_stability.py --id 0x611     # 监听板 1
```

跑之前关掉 PCAN-View，它会独占通道。

## can_gap_hist.py

`iolink_stability.py` 报出异常帧间隔时，用它区分是固件停顿还是采集端批量收报：
同时用驱动硬件时间戳和进程收到时刻算间隔，比较「间隔≈0 的相邻对」数量。

```bash
python tools/can_gap_hist.py -s 5
python tools/can_gap_hist.py -s 5 --id 0x611    # 监听板 1
```

## 注意

- `tools/results/` 已被 `.gitignore` 排除，测试数据不入库。
- 这些脚本默认按自身位置找项目根（`tools/` 的上一级），整个仓库挪位置也能用。
