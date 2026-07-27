#!/usr/bin/env python3
"""
ec_diagnose.py — 力传感器数据诊断工具
=======================================
连接 EC Hand, 以 1Hz 频率持续打印所有传感器原始数据.

用途: 确定 handGetForces() 返回值的正确单位和精度。

用法:
  sudo python3 ec_diagnose.py [网口名]

操作:
  - 让手指自由运动 (无接触) → 看空载读数
  - 用手指轻触桌面 → 看接触读数
  - 用力按压 → 看大力读数
  - 抓取物体 → 看实际抓取力
  - 按 Ctrl+C 退出

根据观察到的读数范围确定正确的缩放因子。
"""

import sys
import os
import time
import signal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from ec_sdk_wrapper import ECHandWrapper, HAND_MODE_POSITION

running = True


def sig_handler(sig, frame):
    global running
    running = False


def main():
    ifname = sys.argv[1] if len(sys.argv) > 1 else "enp0s31f6"

    signal.signal(signal.SIGINT, sig_handler)

    print(f"\n{'='*70}")
    print(f"EC Hand 传感器诊断")
    print(f"网口: {ifname}")
    print(f"{'='*70}")
    print(f"操作提示:")
    print(f"  1. 先不接触任何物体, 观察空载读数")
    print(f"  2. 轻触桌面/物体, 观察接触读数")
    print(f"  3. 用力抓取物体, 观察大力读数")
    print(f"  4. Ctrl+C 退出")
    print(f"{'='*70}\n")

    # 连接
    hand = ECHandWrapper(ifname=ifname)
    hand.connect()
    print()

    # 用位置模式即可 — 我们只需要读传感器
    hand.start_loop(HAND_MODE_POSITION)
    time.sleep(0.5)

    print(f"{'time':>8s} | {'pos[0..5] (deg)':>48s} | {'force[0..4] (raw/10)':>48s} | {'current[0..4] (A*10)':>48s}")
    print(f"{'-'*8}-+-{'-'*48}-+-{'-'*48}-+-{'-'*48}")

    count = 0
    while running:
        pos = hand.get_positions()
        force = hand.get_forces()
        curr = hand.get_currents()

        t = time.strftime("%H:%M:%S")

        pos_str = " ".join(f"{p:6.1f}" for p in pos) if pos else "N/A"
        force_str = " ".join(f"{f:6.1f}" for f in force) if force else "N/A"
        curr_str = " ".join(f"{c:6.2f}" for c in curr) if curr else "N/A"

        print(f"{t:>8s} | {pos_str:>48s} | {force_str:>48s} | {curr_str:>48s}")

        count += 1
        time.sleep(1.0)

    print(f"\n共记录 {count} 条数据")
    hand.stop_loop()
    hand.disconnect()
    print("已断开")


if __name__ == "__main__":
    main()
