#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""抓一段 0x61x（默认 0x612），用驱动硬件时间戳做帧间隔直方图。

用来分辨「帧间隔异常」是固件真的停顿，还是 python-can 批量收报造成的假象：
  - msg.timestamp  ：PCAN 设备时钟（硬件时间戳）
  - time.monotonic ：本进程收到报文的时刻（受调度/USB 批量影响）

如果硬件时间戳的间隔很均匀、而 monotonic 的间隔忽大忽小，
说明问题在接收端，不在固件。

用法：
    python can_gap_hist.py            # 默认抓 5 秒，监听 0x612
    python can_gap_hist.py -s 10
    python can_gap_hist.py --id 0x611 # 指定板号对应的 ID
"""

import argparse
import statistics
import sys
import time

try:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
except Exception:
    pass

DEFAULT_CAN_ID = 0x612


def hist(values, bucket):
    """按 bucket 宽度分桶，返回 [(下限, 数量)]。"""
    h = {}
    for v in values:
        k = round(v / bucket) * bucket
        h[k] = h.get(k, 0) + 1
    return sorted(h.items())


def show(name, gaps):
    if not gaps:
        print("%s: 没有数据" % name)
        return
    g = sorted(gaps)
    n = len(g)
    print("")
    print("=== %s ===" % name)
    print("  样本 %d   最小 %.3f ms   中位 %.3f ms   均值 %.3f ms   最大 %.3f ms"
          % (n, g[0], statistics.median(g), statistics.fmean(g), g[-1]))
    print("  直方图（0.5 ms 一档）:")
    for k, c in hist(g, 0.5):
        if c:
            print("    %6.1f ms : %5d  %s" % (k, c, "#" * min(60, c // 3)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-s", "--seconds", type=float, default=5.0)
    ap.add_argument("--channel", default="PCAN_USBBUS1")
    ap.add_argument("--bitrate", type=int, default=500000)
    ap.add_argument("--id", type=lambda v: int(v, 0), default=DEFAULT_CAN_ID,
                    help="监听的 CAN ID（默认 0x612）")
    args = ap.parse_args()
    can_id = args.id

    import can
    try:
        bus = can.Bus(interface="pcan", channel=args.channel,
                      bitrate=args.bitrate)
    except Exception as e:
        print("打不开 CAN 通道: %s" % e)
        print("常见原因：PCAN-View 正开着（它会独占通道），先关掉再跑。")
        return 2

    hw_ts = []
    mono_ts = []
    try:
        t_end = time.monotonic() + args.seconds
        while time.monotonic() < t_end:
            m = bus.recv(timeout=0.2)
            if m is None or m.arbitration_id != can_id:
                continue
            hw_ts.append(m.timestamp)
            mono_ts.append(time.monotonic())
    finally:
        bus.shutdown()

    if len(hw_ts) < 10:
        print("只收到 %d 帧，样本太少" % len(hw_ts))
        return 1

    print("抓到 %d 帧，跨度 %.3f 秒，平均 %.1f Hz"
          % (len(hw_ts), hw_ts[-1] - hw_ts[0],
             (len(hw_ts) - 1) / (hw_ts[-1] - hw_ts[0])))

    # 时间戳本身的量化步长：看相邻不同值的差
    uniq = sorted(set(hw_ts))
    if len(uniq) > 2:
        steps = [b - a for a, b in zip(uniq, uniq[1:])]
        print("硬件时间戳最小步长 %.6f s（≈%.1f us）"
              % (min(steps), min(steps) * 1e6))

    show("驱动硬件时间戳间隔", [(b - a) * 1000.0
                          for a, b in zip(hw_ts, hw_ts[1:])])
    show("本进程收到时刻间隔", [(b - a) * 1000.0
                          for a, b in zip(mono_ts, mono_ts[1:])])

    # 同一硬件时刻到达但收到时刻不同 = 批量的直接证据
    hw_gaps = [(b - a) * 1000.0 for a, b in zip(hw_ts, hw_ts[1:])]
    mono_gaps = [(b - a) * 1000.0 for a, b in zip(mono_ts, mono_ts[1:])]
    zero_hw = sum(1 for x in hw_gaps if x < 0.01)
    zero_mono = sum(1 for x in mono_gaps if x < 0.01)
    print("")
    print("间隔≈0 的相邻对：硬件 %d 次，进程侧 %d 次" % (zero_hw, zero_mono))
    print("（进程侧明显多于硬件侧 => 批量收报，间隔异常是采集端造成的）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
