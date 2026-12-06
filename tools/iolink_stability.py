#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""IO-Link 主站稳定度监测（默认 30 分钟），数据源为 CAN 总线上的 0x61x。

全程无人值守，不依赖调试口。结果落在脚本同级的 results/ 下。

用法：
    python iolink_stability.py                 # 默认 30 分钟，监听 0x612
    python iolink_stability.py --minutes 1     # 快速自检
    python iolink_stability.py --probe         # 只抓 3 秒，验证帧率和解析
    python iolink_stability.py --id 0x611      # 指定板号对应的 ID

报文格式（固件 CanLink_SendPd）：
    ID 0x612（默认板号 2，--id 可改）, DLC 3
    data[0] = 距离低字节
    data[1] = 距离高字节
    data[2] = 有效位（1=有效）

输出目录 results/can_stab_<时间戳>/：
    per_sec.csv    每秒一行：帧数、有效帧、PD 范围、最大间隔
    events.log     长间隔（疑似掉帧/掉线）和连续无效事件
    progress.log   每 30 秒一行心跳
    summary.txt    人读的汇总
    summary.json   机器读的汇总
"""

import argparse
import json
import os
import sys
import time
from datetime import datetime

try:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
except Exception:
    pass

DEFAULT_CAN_ID = 0x612

# 判定阈值
GAP_WARN_MS = 50.0     # 相邻帧间隔超过这个，记一条事件（正常约 4~6ms）
GAP_BAD_MS = 200.0     # 超过这个基本可以认为链路断过
PD_JUMP = 50           # 相邻帧 PD 差 > 50（0.1mm 单位，即 5mm）算跳变
SILENCE_MS = 500.0     # recv 超时这么久没帧，认为总线静默

PROGRESS_EVERY_S = 30.0


def parse_frame(data):
    """返回 (pd_raw, valid)。DLC 不足时返回 None。"""
    if len(data) < 3:
        return None
    return (data[0] | (data[1] << 8), 1 if data[2] else 0)


def summarize(st):
    s = dict(st)
    dur = s["duration_s"]
    n = s["frames"]
    s["frame_rate_hz"] = round(n / dur, 2) if dur > 0 else 0.0
    s["valid_ratio"] = round(s["valid_frames"] / n, 4) if n else 0.0
    if s["pd_count"]:
        mean = s["pd_sum"] / s["pd_count"]
        var = max(0.0, s["pd_sumsq"] / s["pd_count"] - mean * mean)
        s["pd_mean"] = round(mean, 2)
        s["pd_stdev"] = round(var ** 0.5, 2)
        s["pd_span_mm"] = round((s["pd_max"] - s["pd_min"]) / 10.0, 2)
    if s["gap_count"]:
        s["gap_mean_ms"] = round(s["gap_sum"] / s["gap_count"], 2)
    for k in ("pd_sum", "pd_sumsq"):
        s.pop(k, None)
    return s


def write_summary_txt(path, s, can_id):
    L = []
    L.append("IO-Link 主站 CAN 稳定度监测报告")
    L.append("=" * 44)
    L.append("开始      : %s" % s["started"])
    L.append("结束      : %s" % s["ended"])
    L.append("时长      : %.1f 秒" % s["duration_s"])
    L.append("")
    L.append("报文      : ID 0x%03X, DLC 3" % can_id)
    L.append("总帧数    : %d" % s["frames"])
    L.append("平均帧率  : %.2f Hz" % s["frame_rate_hz"])
    L.append("有效帧    : %d  (%.2f%%)" % (s["valid_frames"],
                                          s["valid_ratio"] * 100))
    L.append("")
    L.append("帧间隔(ms): 均值 %.2f  最小 %.2f  最大 %.2f"
             % (s["gap_mean_ms"], s["gap_min_ms"], s["gap_max_ms"]))
    L.append("  > %.0fms : %d 次" % (GAP_WARN_MS, s["gaps_warn"]))
    L.append("  > %.0fms : %d 次（疑似掉线）" % (GAP_BAD_MS, s["gaps_bad"]))
    L.append("")
    if s["pd_count"]:
        L.append("距离(0.1mm 原始值):")
        L.append("  样本 %d  最小 %d  最大 %d" % (s["pd_count"], s["pd_min"],
                                                  s["pd_max"]))
        L.append("  均值 %.2f  标准差 %.2f  极差 %.2f mm"
                 % (s["pd_mean"], s["pd_stdev"], s["pd_span_mm"]))
        L.append("  首帧 %d  末帧 %d" % (s["pd_first"], s["pd_last"]))
        L.append("  跳变(>%.0fmm): %d 次" % (PD_JUMP / 10.0, s["pd_jumps"]))
    L.append("")
    L.append("无效帧连续段: %d 次，最长 %d 帧"
             % (s["invalid_runs"], s["invalid_run_max"]))
    L.append("总线静默(>%.0fms): %d 次" % (SILENCE_MS, s["silences"]))
    open(path, "w", encoding="utf-8").write("\n".join(L) + "\n")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--minutes", type=float, default=30.0)
    ap.add_argument("--channel", default="PCAN_USBBUS1")
    ap.add_argument("--bitrate", type=int, default=500000)
    ap.add_argument("--id", type=lambda v: int(v, 0), default=DEFAULT_CAN_ID,
                    help="监听的 CAN ID（默认 0x612）")
    ap.add_argument("--probe", action="store_true")
    args = ap.parse_args()
    can_id = args.id

    import can
    bus = can.Bus(interface="pcan", channel=args.channel, bitrate=args.bitrate)
    try:
        if args.probe:
            t0 = time.monotonic()
            n = 0
            sample = None
            while time.monotonic() - t0 < 3.0:
                m = bus.recv(timeout=0.2)
                if m is not None and m.arbitration_id == can_id:
                    n += 1
                    if sample is None:
                        sample = parse_frame(m.data)
            print("3 秒内 0x%03X 帧数 %d，约 %.1f Hz，样例 %s"
                  % (can_id, n, n / 3.0, sample))
            return 0

        duration_s = args.minutes * 60.0
        outdir = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                              "results",
                              "can_stab_" + datetime.now().strftime("%Y%m%d_%H%M%S"))
        os.makedirs(outdir, exist_ok=True)

        per_sec_f = open(os.path.join(outdir, "per_sec.csv"), "w",
                         encoding="utf-8", newline="")
        per_sec_f.write("sec,frames,valid_frames,pd_last,pd_min,pd_max,max_gap_ms\n")
        ev_f = open(os.path.join(outdir, "events.log"), "w", encoding="utf-8")
        prog_f = open(os.path.join(outdir, "progress.log"), "w", encoding="utf-8")

        def log(msg):
            line = "[%s] %s" % (datetime.now().strftime("%H:%M:%S"), msg)
            print(line, flush=True)
            prog_f.write(line + "\n")
            prog_f.flush()

        def event(msg):
            line = "[%s] %s" % (datetime.now().strftime("%H:%M:%S"), msg)
            ev_f.write(line + "\n")
            ev_f.flush()

        log("输出目录: %s" % outdir)
        log("计划 %.1f 分钟，监听 0x%03X @ %d bps"
            % (args.minutes, can_id, args.bitrate))

        st = {
            "started": datetime.now().isoformat(timespec="seconds"),
            "frames": 0, "valid_frames": 0,
            "pd_count": 0, "pd_sum": 0.0, "pd_sumsq": 0.0,
            "pd_min": None, "pd_max": None, "pd_first": None, "pd_last": None,
            "pd_jumps": 0,
            "gap_count": 0, "gap_sum": 0.0, "gap_min_ms": None, "gap_max_ms": 0.0,
            "gaps_warn": 0, "gaps_bad": 0,
            "invalid_runs": 0, "invalid_run_max": 0,
            "silences": 0,
        }

        t_start = time.monotonic()
        last_t = None
        last_pd = None
        inv_run = 0
        last_beat = t_start

        # 每秒聚合
        cur_sec = 0
        sec_frames = 0
        sec_valid = 0
        sec_pd_min = None
        sec_pd_max = None
        sec_pd_last = None
        sec_gap_max = 0.0

        def flush_second(sec):
            nonlocal sec_frames, sec_valid, sec_pd_min, sec_pd_max
            nonlocal sec_pd_last, sec_gap_max
            if sec_frames or sec_pd_last is not None:
                per_sec_f.write("%d,%d,%d,%s,%s,%s,%.2f\n" % (
                    sec, sec_frames, sec_valid,
                    "" if sec_pd_last is None else sec_pd_last,
                    "" if sec_pd_min is None else sec_pd_min,
                    "" if sec_pd_max is None else sec_pd_max,
                    sec_gap_max))
                per_sec_f.flush()
            sec_frames = 0
            sec_valid = 0
            sec_pd_min = None
            sec_pd_max = None
            sec_pd_last = None
            sec_gap_max = 0.0

        while True:
            now = time.monotonic()
            elapsed = now - t_start
            if elapsed >= duration_s:
                break

            msg = bus.recv(timeout=0.5)
            if msg is None:
                st["silences"] += 1
                event("总线静默 >%.0fms" % SILENCE_MS)
                continue
            if msg.arbitration_id != can_id:
                continue

            now = time.monotonic()
            elapsed = now - t_start
            sec = int(elapsed)

            if sec != cur_sec:
                flush_second(cur_sec)
                cur_sec = sec

            parsed = parse_frame(msg.data)
            if parsed is None:
                event("DLC 不足: %s" % msg.data.hex(" "))
                continue
            pd, valid = parsed

            st["frames"] += 1
            sec_frames += 1

            if last_t is not None:
                gap_ms = (now - last_t) * 1000.0
                st["gap_count"] += 1
                st["gap_sum"] += gap_ms
                if st["gap_min_ms"] is None or gap_ms < st["gap_min_ms"]:
                    st["gap_min_ms"] = gap_ms
                if gap_ms > st["gap_max_ms"]:
                    st["gap_max_ms"] = gap_ms
                if gap_ms > sec_gap_max:
                    sec_gap_max = gap_ms
                if gap_ms > GAP_WARN_MS:
                    st["gaps_warn"] += 1
                    event("帧间隔 %.1f ms" % gap_ms)
                if gap_ms > GAP_BAD_MS:
                    st["gaps_bad"] += 1
            last_t = now

            if valid:
                st["valid_frames"] += 1
                sec_valid += 1
                st["pd_count"] += 1
                st["pd_sum"] += pd
                st["pd_sumsq"] += float(pd) * pd
                if st["pd_min"] is None or pd < st["pd_min"]:
                    st["pd_min"] = pd
                if st["pd_max"] is None or pd > st["pd_max"]:
                    st["pd_max"] = pd
                if st["pd_first"] is None:
                    st["pd_first"] = pd
                st["pd_last"] = pd
                if last_pd is not None and abs(pd - last_pd) > PD_JUMP:
                    st["pd_jumps"] += 1
                last_pd = pd
                if sec_pd_min is None or pd < sec_pd_min:
                    sec_pd_min = pd
                if sec_pd_max is None or pd > sec_pd_max:
                    sec_pd_max = pd
                sec_pd_last = pd
                inv_run = 0
            else:
                inv_run += 1
                if inv_run == 1:
                    st["invalid_runs"] += 1
                if inv_run > st["invalid_run_max"]:
                    st["invalid_run_max"] = inv_run

            if now - last_beat >= PROGRESS_EVERY_S:
                last_beat = now
                log("进度 %4.1f/%.0f 分  帧 %7d  %.1fHz  有效 %.1f%%  末帧 PD %s"
                    % (elapsed / 60.0, args.minutes, st["frames"],
                       st["frames"] / elapsed if elapsed > 0 else 0,
                       (st["valid_frames"] / st["frames"] * 100) if st["frames"] else 0,
                       st["pd_last"]))

        flush_second(cur_sec)
        st["duration_s"] = round(time.monotonic() - t_start, 1)
        st["ended"] = datetime.now().isoformat(timespec="seconds")
        if st["gap_min_ms"] is None:
            st["gap_min_ms"] = 0.0

        per_sec_f.close()
        ev_f.close()

        summary = summarize(st)
        write_summary_txt(os.path.join(outdir, "summary.txt"), summary, can_id)
        json.dump(summary, open(os.path.join(outdir, "summary.json"), "w",
                                encoding="utf-8"), ensure_ascii=False, indent=2)

        log("完成。汇总:")
        for line in open(os.path.join(outdir, "summary.txt"), encoding="utf-8"):
            log("  " + line.rstrip())
        prog_f.close()
        return 0
    finally:
        try:
            bus.shutdown()
        except Exception:
            pass


if __name__ == "__main__":
    sys.exit(main())
