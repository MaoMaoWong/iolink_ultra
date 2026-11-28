#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""读固件里的周期统计（g_master_stats），不需要 CAN 分析仪。

固件在 User/App/iolink_master.c 里维护 g_master_stats：
相邻两次成功出帧的间隔分布，用 TIM3 的 1MHz 计数测量。

用法：
    python iolink_stats.py              # 读一次
    python iolink_stats.py --reset      # 先清零再读（等 2 秒）
    python iolink_stats.py -w 10        # 每秒读一次，共 10 次

输出：均值/最小/最大间隔、失败与重试次数、间隔直方图（非零档）。
"""

import argparse
import os
import re
import sys
import time

try:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
except Exception:
    pass

BUCKET_US = 100
BUCKETS = 64
STATS_SIZE = 148

# 结构体字段偏移（见 iolink_master.h 的 Master_Stats_TypeDef）
OFF_CNT, OFF_SUM = 0, 4
OFF_MIN, OFF_MAX = 8, 10
OFF_FAIL, OFF_RETRY = 12, 16
OFF_HIST = 20


def find_symbols(project_dir):
    map_path = os.path.join(project_dir, "MDK-ARM", "iolink_ultra",
                            "iolink_ultra.map")
    text = open(map_path, encoding="utf-8", errors="replace").read()

    def find(name):
        m = re.search(r"^\s+%s\s+(0x[0-9a-fA-F]+)\s+Data" % re.escape(name),
                      text, re.M)
        return int(m.group(1), 16) if m else None

    addr = find("g_master_stats")
    if addr is None:
        raise SystemExit("map 里找不到 g_master_stats")
    return {
        "stats": addr,
        "have": find("s_stat_have"),   # 可能不存在（被优化掉）
    }


def decode(raw):
    u16 = lambda o: raw[o] | (raw[o + 1] << 8)
    u32 = lambda o: raw[o] | (raw[o + 1] << 8) | (raw[o + 2] << 16) | (raw[o + 3] << 24)
    hist = [u16(OFF_HIST + i * 2) for i in range(BUCKETS)]
    return {
        "cnt": u32(OFF_CNT), "sum_us": u32(OFF_SUM),
        "min_us": u16(OFF_MIN), "max_us": u16(OFF_MAX),
        "fail": u32(OFF_FAIL), "retry": u32(OFF_RETRY),
        "hist": hist,
    }


def print_stats(s):
    n = s["cnt"]
    print("间隔样本 %d" % n)
    if n:
        print("  均值 %.1f us (%.3f ms)   最小 %d us   最大 %d us"
              % (s["sum_us"] / n, s["sum_us"] / n / 1000.0,
                 s["min_us"], s["max_us"]))
        print("  等效 %.2f Hz" % (1e6 / (s["sum_us"] / n)))
    print("事务失败 %d 次   重试 %d 次" % (s["fail"], s["retry"]))
    if n:
        print("  直方图（每档 %.0f us，只列非零）:" % BUCKET_US)
        for i, c in enumerate(s["hist"]):
            if c:
                lo = i * BUCKET_US
                hi = "以上" if i == BUCKETS - 1 else "~%d" % (lo + BUCKET_US)
                print("    %5d %s us : %6d  (%.1f%%)"
                      % (lo, hi, c, c * 100.0 / n))


def main():
    # 脚本放在 <项目根>/tools/ 下，项目根就是它的上一级
    default_project = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

    ap = argparse.ArgumentParser()
    ap.add_argument("--project", default=default_project,
                    help="Keil 工程根目录（含 MDK-ARM/iolink_ultra/iolink_ultra.map）")
    ap.add_argument("--target", default="stm32f072cbtx")
    ap.add_argument("--reset", action="store_true")
    ap.add_argument("-w", "--watch", type=int, default=0,
                    help="每秒读一次，共 N 次")
    args = ap.parse_args()

    sym = find_symbols(args.project)
    from pyocd.core.helpers import ConnectHelper
    session = ConnectHelper.session_with_chosen_probe(
        target_override=args.target, auto_open=False)
    session.open()
    target = session.target
    try:
        if args.reset:
            target.write_memory_block8(sym["stats"],
                                       bytes(STATS_SIZE))          # 全 0
            target.write_memory_block8(sym["stats"] + OFF_MIN,
                                       bytes([0xFF, 0xFF]))        # min = 0xFFFF
            if sym["have"] is not None:
                target.write_memory_block8(sym["have"], bytes([0]))  # 重设基准
            print("已清零，等待 2 秒重新积累…")
            time.sleep(2.0)

        rounds = max(1, args.watch)
        for i in range(rounds):
            raw = bytes(target.read_memory_block8(sym["stats"], STATS_SIZE))
            if rounds > 1:
                print("---- 第 %d 次 ----" % (i + 1))
            print_stats(decode(raw))
            if i != rounds - 1:
                time.sleep(1.0)
        return 0
    finally:
        try:
            session.close()
        except Exception:
            pass


if __name__ == "__main__":
    sys.exit(main())
