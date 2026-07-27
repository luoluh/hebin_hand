#!/usr/bin/env python3
"""
ec_object_calibrator.py — 物体抓取角度标定工具
==================================================
交互式标定灵巧手对不同物体的最佳抓取角度。

功能:
  1. 连接灵巧手
  2. 张开手指
  3. 读取力基线 (消除残留读数)
  4. 放置物体
  5. 手自动分步闭合, 接触物体时自动停
  6. 记录最终的关节角度 + 接触力到 JSON
  7. 支持给物体命名 (英文), 重名可选择覆盖或跳过

用法:
  sudo python3 ec_object_calibrator.py [网口名]

示例:
  sudo python3 ec_object_calibrator.py
  sudo python3 ec_object_calibrator.py eth0
"""

import sys
import os
import json
import time
import signal

# ── 确保模块可导入 ──
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from ec_sdk_wrapper import ECHandWrapper, HAND_MODE_POSITION
from ec_config import JOINT_NAMES, FORCE_FINGER_NAMES

# =========================================================================
# 配置
# =========================================================================

# 张开姿势 (0° = 完全伸直)
OPEN_POSE = [5.0, 5.0, 5.0, 5.0, 5.0, 5.0]

# 闭合姿势 (大幅闭合, 直至碰到物体自行停下)
CLOSE_POSE = [40.0, 75.0, 75.0, 75.0, 75.0, 50.0]

# 接触判定参数
FORCE_THRESHOLD = 80   # 有效力超过此值判定接触 (减去基线后)
MOVE_THRESHOLD = 5.0  # 手指至少移动此角度才判断为有物体

JSON_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                         "calibrated_objects.json")


# =========================================================================
# JSON 数据管理
# =========================================================================


def load_calibrations() -> dict:
    """读取已有标定数据"""
    if os.path.exists(JSON_PATH):
        try:
            with open(JSON_PATH) as f:
                return json.load(f)
        except (json.JSONDecodeError, IOError):
            return {}
    return {}


def save_calibrations(data: dict):
    """保存标定数据到 JSON"""
    with open(JSON_PATH, 'w') as f:
        json.dump(data, f, indent=2, ensure_ascii=False)
    print(f"  ✓ 已保存 → {JSON_PATH}")


def pick_name(data: dict) -> tuple:
    """
    交互式输入物体名称。若重名, 询问覆盖/跳过。

    Returns:
        (name, should_save) — name=None 表示跳过
    """
    while True:
        prompt = "  物体名称 (英文, 如 water_bottle): "
        name = input(prompt).strip().lower()
        if not name:
            print("  ⚠ 名称不能为空")
            continue
        safe_name = "".join(c if c.isalnum() or c in "_-" else "_" for c in name)
        if safe_name != name:
            print(f"  名称已简化为: {safe_name}")
            name = safe_name

        if name in data:
            print(f"  ⚠ 名称 '{name}' 已存在:")
            old = data[name]
            print(f"     记录时间: {old.get('timestamp', '?')}")
            print(f"     关节角度: {[f'{v:.1f}°' for v in old.get('actual_pos', [])]}")
            choice = input("  [O]覆盖 / [S]跳过 / [R]重命名: ").strip().upper()
            if choice == 'S':
                return (None, False)
            elif choice == 'R':
                continue
            elif choice == 'O':
                return (name, True)
            else:
                print("  无效选择, 默认跳过")
                return (None, False)

        return (name, True)


def read_force_baseline(hand: ECHandWrapper, n_samples: int = 8) -> list:
    """
    读取力基线 — 取多组采样中每根手指的最小值。
    目的是消除前一次操作的残留力读数。
    """
    samples = []
    for _ in range(n_samples):
        f = hand.get_forces()
        if f:
            samples.append(f)
        time.sleep(0.05)

    if not samples:
        return [0.0] * 5

    baseline = [min(s[i] for s in samples) for i in range(5)]
    return baseline


# =========================================================================
# 标定流程
# =========================================================================


def calibrate_object(hand: ECHandWrapper) -> dict:
    """
    单次物体标定流程:
      张开 → 读力基线 → 放置物体 → 分步闭合 → 接触即停 → 记录角度
    """
    print(f"\n{'─'*60}")
    print(f"  标定流程:")
    print(f"    1. 手张开到 {[f'{v:.0f}°' for v in OPEN_POSE]}")
    print(f"    2. 读取力基线 (消除残留)")
    print(f"    3. 你放置物体在手心")
    print(f"    4. 手分步闭合, 接触物体自动停")
    print(f"    5. 记录角度并命名保存")
    print(f"{'─'*60}")
    input(f"\n  ⏎ 准备好后按 Enter...")

    # ── Phase 1: POSITION 模式张开 ──
    print(f"\n  🖐 张开中...")
    hand.set_mode(HAND_MODE_POSITION)
    time.sleep(0.02)

    # 先检查 WKC
    wkc = hand.wkc
    print(f"     WKC={wkc} {'✓' if wkc >= 2 else '⚠ 通信异常! 请重新上电'}")
    if wkc < 2:
        print(f"     ⚠ WKC<2 表示 EtherCAT 通信中断, 手不会动")
        print(f"     请重启灵巧手电源后重新运行")

    hand.set_positions(OPEN_POSE)
    time.sleep(2.0)

    open_actual = hand.get_positions() or OPEN_POSE
    start_actual = list(open_actual) if open_actual else list(OPEN_POSE)
    print(f"     实际位置: {[f'{v:.1f}°' for v in start_actual]}")

    # ── Phase 2: 读取力基线 ──
    baseline = read_force_baseline(hand)
    print(f"     力基线:   {[f'{v:.0f}' for v in baseline]}  "
          f"(消除残留, 阈值={FORCE_THRESHOLD})")

    input(f"\n  🤲 请放置物体在手心, 然后按 Enter 开始闭合...")

    # ── Phase 3: 位置模式分步闭合 ──
    print(f"  ✊ 闭合中 (最终目标: {[f'{v:.0f}°' for v in CLOSE_POSE]})...")

    steps = [
        ("  ① 1/3 接近", [v * 0.33 for v in CLOSE_POSE], 1.5),
        ("  ② 2/3 接近", [v * 0.66 for v in CLOSE_POSE], 2.0),
        ("  ③ 精细接触", CLOSE_POSE, 3.0),
    ]

    last_actual = list(start_actual)
    final_force = [0.0] * 5
    max_force_raw = 0.0
    contacted = False

    for label, target_pos, wait_time in steps:
        if contacted:
            break

        # 发送目标位置
        hand.set_mode(HAND_MODE_POSITION)
        time.sleep(0.02)
        hand.set_positions(target_pos)

        # 等手开始运动
        time.sleep(0.5)

        # 监控力和位置
        check_start = time.time()
        stable_contact = 0

        while time.time() - check_start < wait_time:
            forces = hand.get_forces()
            actual = hand.get_positions() or last_actual

            if forces:
                mf = max(forces)
                if mf > max_force_raw:
                    max_force_raw = mf
                    final_force = list(forces)
                    last_actual = list(actual)

                # 有效力 = 原始力 - 基线
                effective = max(forces[i] - baseline[i] for i in range(5))

                # 手是否移动了(相对于张开后实际位置)
                has_moved = any(abs(actual[i] - start_actual[i]) > MOVE_THRESHOLD
                                for i in range(6))

                if effective > FORCE_THRESHOLD and has_moved:
                    stable_contact += 1
                    if stable_contact >= 2:  # 连续 2 次确认才判定接触
                        contact_force = max(forces)
                        print(f"      ✓ 接触! effective={effective:.0f} "
                              f"raw={contact_force:.0f}")
                        contacted = True
                        break
                else:
                    stable_contact = 0

            time.sleep(0.05)

        # 当前步结束, 记录位置
        a = hand.get_positions() or last_actual
        print(f"    {label}: pos={[f'{v:.1f}°' for v in a]} "
              f"max_f={max_force_raw:.0f}{' ✅接触' if contacted else ''}")

    # ── 最终记录 ──
    time.sleep(0.3)
    actual = hand.get_positions() or last_actual
    forces = hand.get_forces()
    currents = hand.get_currents()
    pos_delta = sum(abs(actual[i] - start_actual[i]) for i in range(6))

    if not contacted:
        print(f"  ⚠ 未检测到接触 (max_raw={max_force_raw:.0f}, "
              f"pos_delta={pos_delta:.1f}°)")

    result = {
        "actual_pos": [round(v, 2) for v in actual],
        "target_pos": CLOSE_POSE,
        "open_pos": OPEN_POSE,
        "force": [round(v, 1) for v in forces] if forces else [],
        "force_baseline": [round(v, 1) for v in baseline],
        "current": [round(v, 1) for v in currents] if currents else [],
        "max_force": round(max_force_raw, 1),
        "position_change_deg": round(pos_delta, 1),
        "contact_detected": contacted,
        "timestamp": time.strftime("%Y-%m-%d %H:%M:%S"),
    }

    print(f"\n  📐 记录结果:")
    print(f"     关节角度: {[f'{v:.1f}°' for v in actual]}")
    print(f"     接触力:   {[f'{v:.0f}' for v in forces] if forces else 'N/A'}")
    print(f"     最大力:   {max_force_raw:.0f}")
    print(f"     位姿变化: {pos_delta:.1f}° (张开→接触)")

    return result


# =========================================================================
# 主循环
# =========================================================================


def main():
    ifname = sys.argv[1] if len(sys.argv) > 1 else "enp0s31f6"

    # ── 加载已有数据 ──
    data = load_calibrations()
    print(f"\n  📁 已有标定数据: {len(data)} 个物体")
    for name in sorted(data):
        tc = data[name]
        a = tc.get('actual_pos', [])
        f = tc.get('max_force', 0)
        print(f"    - {name:25s} pos={[f'{v:.0f}°' for v in a]}  "
              f"max_f={f:.0f}")

    # ── 连接 ──
    print(f"\n  🔌 连接灵巧手 ({ifname})...")
    hand = ECHandWrapper(ifname=ifname)
    try:
        hand.connect()
    except Exception as e:
        print(f"  ❌ 连接失败: {e}")
        return 1

    hand.start_loop(HAND_MODE_POSITION)
    time.sleep(0.2)
    print(f"  ✅ 已连接, 控制循环就绪")

    # ── 交互主循环 ──
    running = True

    def sigint(sig, frame):
        nonlocal running
        print("\n\n  中断信号, 正在退出...")
        running = False

    signal.signal(signal.SIGINT, sigint)

    try:
        while running:
            print(f"\n{'='*60}")
            print(f"  [G] 标定新物体  [L] 列出已有  [Q] 退出")
            print(f"{'='*60}")
            cmd = input("  选择: ").strip().upper()

            if cmd == 'Q':
                break

            elif cmd == 'L':
                data = load_calibrations()
                if not data:
                    print("  📭 无标定数据")
                else:
                    print(f"\n  📚 已标定物体 ({len(data)}):")
                    for name in sorted(data):
                        tc = data[name]
                        a = tc.get('actual_pos', [])
                        f = tc.get('max_force', 0)
                        t = tc.get('timestamp', '?')
                        cd = "✅接触" if tc.get('contact_detected') else "⚠无接触"
                        print(f"    {name:25s} pos={[f'{v:5.1f}°' for v in a]}  "
                              f"f={f:5.0f}  {cd}  ({t})")

            elif cmd == 'G':
                result = calibrate_object(hand)

                if result.get('position_change_deg', 0) < 5:
                    print(f"\n  ⚠ 手几乎没动, 可能没有正确放置物体")
                    ok = input("  仍然保存? (y/N): ").strip().upper()
                    if ok != 'Y':
                        print("  已放弃保存")
                        continue

                data = load_calibrations()
                name, should_save = pick_name(data)
                if name is None or not should_save:
                    print("  已跳过保存")
                    continue

                result["name"] = name
                data[name] = result
                save_calibrations(data)
                print(f"  ✅ '{name}' 标定完成")

            else:
                print("  无效输入, 请选择 G/L/Q")

    except Exception as e:
        print(f"\n  ❌ 错误: {e}")
        import traceback
        traceback.print_exc()
    finally:
        print(f"\n  正在退出...")
        try:
            hand.stop_loop()
            hand.disconnect()
        except Exception:
            pass
        print(f"  ✅ 已断开")
        print(f"  📁 标定数据: {JSON_PATH}")

    return 0


if __name__ == "__main__":
    sys.exit(main())
