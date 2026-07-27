#!/usr/bin/env python3
"""
单指自检 + 故障清除 + 标定

用法: sudo python3 ec_finger_check.py [网口名]
"""

import sys, os, time, ctypes
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from ec_sdk_wrapper import ECHandWrapper, HAND_MODE_POSITION
from ec_sdk_wrapper import _lib as clib

OPEN = [5, 5, 5, 5, 5, 5]
NAMES = ["拇指弯", "食指", "中指", "无名指", "小指", "拇指侧摆"]
ifname = sys.argv[1] if len(sys.argv) > 1 else "enp0s31f6"

hand = ECHandWrapper(ifname=ifname)
hand.connect()
print(f"  WKC={hand.wkc}")

hand.start_loop(HAND_MODE_POSITION)
time.sleep(0.3)

# ── 1. 读取初始状态 ──
print("\n=== 1. 初始状态 ===")
pos = hand.get_positions()
force = hand.get_forces()
cur = hand.get_currents()
print(f"  pos:   {[f'{v:.1f}°' for v in (pos or [])]}")
print(f"  force: {[f'{v:.0f}' for v in (force or [])]}")
print(f"  cur:   {[f'{v:.1f}A' for v in (cur or [])]}")

# ── 2. 清除错误 ──
print("\n=== 2. 清除错误 ===")
ret = clib.clearHandError(hand._handle)
print(f"  clearHandError() = {ret} {'✓' if ret == 0 else '✗'}")

# ── 3. 张开 ──
print("\n=== 3. 张开 ===")
hand.set_positions(OPEN)
time.sleep(2.0)
pos = hand.get_positions()
print(f"  actual: {[f'{v:.1f}°' for v in (pos or [])]}")

# ── 4. 记录初始位置 ──
init_pos = hand.get_positions()
print("\n=== 4. 逐指闭合测试 (target=20°) ===")
stuck = []
for i in range(6):
    # 记录起始位置
    before = hand.get_positions()
    start_i = before[i] if before else -99

    target = list(before or OPEN)
    target[i] = 20.0
    hand.set_positions(target)
    time.sleep(2.0)

    actual = hand.get_positions()
    pos_i = actual[i] if actual else -99

    # 正确判定: 手指应向 20° 方向移动至少 5°
    moved = actual and abs(pos_i - 20.0) < 8.0  # 在目标 8° 以内算到位

    if moved:
        print(f"  [{i}] {NAMES[i]:6s}: ✓ {start_i:.1f}° → {pos_i:.1f}°")
    else:
        stuck.append(i)
        if actual and abs(pos_i - start_i) < 1.0:
            reason = "完全不动 — 驱动/机械故障"
        else:
            reason = f"位置异常 start={start_i:.1f} now={pos_i:.1f}"
        print(f"  [{i}] {NAMES[i]:6s}: ✗ STUCK {reason}")
        print(f"       target=20.0°  actual={pos_i:.1f}°  moved={abs(pos_i-start_i):.1f}°")

hand.set_positions(OPEN)
time.sleep(1.0)

# ── 5. 尝试恢复 ──
if stuck:
    print(f"\n=== 5. 尝试恢复 {[NAMES[i] for i in stuck]} ===")

    # 5a: clearHandError
    print("  5a. clearHandError()...")
    clib.clearHandError(hand._handle)
    time.sleep(0.5)
    for i in list(stuck):
        target = list(OPEN)
        target[i] = 25.0
        hand.set_positions(target)
        time.sleep(2.0)
        actual = hand.get_positions()
        if actual and abs(actual[i] - 25.0) < 8.0:
            print(f"  [{i}] {NAMES[i]:6s}: ✓ 恢复! → {actual[i]:.1f}°")
            stuck.remove(i)

    # 5b: setZeroCalibration
    if stuck:
        print(f"\n  5b. {[NAMES[i] for i in stuck]} 仍卡住, 尝试标定...")
        print("  ⚠ 手指会自动运动! 确保无障碍物!")
        ok = input("  继续? (y/N): ").strip().upper()
        if ok == 'Y':
            ret = clib.setZeroCalibration(hand._handle)
            print(f"  setZeroCalibration() = {ret}")
            time.sleep(3.0)
            for i in list(stuck):
                target = list(OPEN)
                target[i] = 25.0
                hand.set_positions(target)
                time.sleep(2.0)
                actual = hand.get_positions()
                if actual and abs(actual[i] - 25.0) < 8.0:
                    print(f"  [{i}] {NAMES[i]:6s}: ✓ 恢复! → {actual[i]:.1f}°")
                    stuck.remove(i)
                else:
                    print(f"  [{i}] {NAMES[i]:6s}: ✗ 标定无效")

    if stuck:
        print(f"\n  ❌ 无法恢复: {[NAMES[i] for i in stuck]}")
        print(f"  建议联系厂家返修")

hand.set_positions(OPEN)
time.sleep(1.0)
hand.stop_loop()
hand.disconnect()
print("\ndone")
