#!/usr/bin/env python3
"""
ec_formal_experiment.py — 触觉 vs 无触觉 对比实验
=====================================================
交互式切换物体, 每个物体自动跑完 10 Position + 10 Impedance。

流程:
  1. 列出已标定物体
  2. 选择物体
  3. Baseline:  10 次纯位置抓取 (只用标定角度+偏移, 不加力控)
  4. 冷却 5 分钟
  5. Touch:     10 次力控抓取 (标定角度+偏移+自适应力控)
  6. 选择下一个物体或结束

角度: 在标定接触角度的基础上再多闭合 3°, 确保抓稳

CSV 命名: logs/touch_stand_20260723_143000.csv / logs/baseline_water_bottle_20260723_143500.csv

用法:
  sudo python3 ec_formal_experiment.py
  sudo python3 ec_formal_experiment.py --interface eth0
"""

import sys
import os
import json
import time
import signal
import argparse
import select
from datetime import datetime

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from ec_config import CFG, HandConfig
from ec_sdk_wrapper import ECHandWrapper
from ec_controller import BaselineController, TouchController
from ec_logger import ECLogger

# =========================================================================
# 配置
# =========================================================================

TRIALS_PER_MODE = 10          # 每个模式抓取次数
MIN_COOLDOWN = 180            # 最低冷却 3 分钟, 之后按 Enter 继续
ANGLE_OFFSET_DEG = 1.0        # 在标定角度上微调 (不推走物体)

JSON_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                         "calibrated_objects.json")


def load_objects() -> dict:
    if not os.path.exists(JSON_PATH):
        print(f"❌ 标定文件不存在: {JSON_PATH}")
        print(f"   请先运行 ec_object_calibrator.py 标定物体")
        sys.exit(1)
    with open(JSON_PATH) as f:
        return json.load(f)


def apply_offset(calib_pos: list, offset: float) -> list:
    """在标定角度上多闭合几度, 确保抓稳。不超过关节上限。"""
    from ec_config import JOINT_MAX_DEG
    return [min(JOINT_MAX_DEG[i], calib_pos[i] + offset) for i in range(6)]


def pick_object(calib_data: dict) -> str:
    """交互式选择物体"""
    names = sorted(calib_data.keys())
    print(f"\n  已标定物体:")
    for i, name in enumerate(names):
        pos = calib_data[name].get("actual_pos", [])
        ts = calib_data[name].get("timestamp", "?")
        print(f"    [{i+1}] {name:25s} "
              f"pos={[f'{v:.0f}°' for v in pos]}  ({ts})")
    print(f"    [0] 结束实验")

    while True:
        try:
            choice = input(f"\n  选择物体 (1-{len(names)}): ").strip()
            if choice == '0':
                return None
            idx = int(choice) - 1
            if 0 <= idx < len(names):
                return names[idx]
            print(f"  无效, 请输入 1-{len(names)}")
        except (ValueError, KeyboardInterrupt):
            return None


def run_block(ctrl, hand_name: str, logger: ECLogger,
              object_name: str, grasp_pose: list, object_type: str,
              n_trials: int, label: str, step_mode: bool = False) -> int:
    """执行 N 次抓取并记录。返回成功完成的 trial 数。"""
    if object_type == "rigid":
        CFG.grasp_rigid_pose = list(grasp_pose)
    else:
        CFG.grasp_compliant_pose = list(grasp_pose)

    succeeded = 0
    for trial in range(1, n_trials + 1):
        if step_mode:
            input(f"\n    [{label}] trial {trial}/{n_trials}: "
                  f"🤲 放好物体, 按 Enter 抓取...")

        try:
            phases = ctrl.grasp(trial, object_type)
        except Exception as e:
            print(f"    ❌ trial {trial}: {e}")
            continue

        for phase_name, snapshot in phases:
            logger.log_phase(
                hand_name=hand_name,
                experiment="grasp",
                trial=trial,
                phase=phase_name,
                object_type=object_name,
                snapshot=snapshot,
                note=f"{label} trial={trial}/{n_trials}",
            )

        succeeded += 1
        progress = "✓" if trial % 5 == 0 or trial == n_trials else "·"
        print(f"    {progress}", end="", flush=True)
    print()
    return succeeded


def main():
    parser = argparse.ArgumentParser(description="触觉 vs 无触觉 对比实验")
    parser.add_argument("--mode", choices=["baseline", "touch", "both"],
                        default="both",
                        help="baseline=纯位置 | touch=力控 | both=两者 (默认)")
    parser.add_argument("--interface", type=str, default="enp0s31f6")
    parser.add_argument("--output", default="logs")
    parser.add_argument("--step", action="store_true",
                        help="逐次确认: 每次抓取前按 Enter")
    args = parser.parse_args()

    calib_data = load_objects()
    print(f"📁 已标定: {len(calib_data)} 个物体\n")

    running = True

    def sigint(sig, frame):
        nonlocal running
        running = False
    signal.signal(signal.SIGINT, sigint)

    while running:
        # ── 选物体 ──
        obj_name = pick_object(calib_data)
        if obj_name is None:
            if running:
                print("实验结束")
            break

        calib = calib_data[obj_name]
        calib_pos = calib.get("actual_pos", [30, 55, 55, 55, 55, 35])
        grasp_pose = apply_offset(calib_pos, ANGLE_OFFSET_DEG)

        # 判断刚/柔性
        rigid_objects = {"stand", "water_bottle", "oil_bottle"}
        object_type = "rigid" if obj_name in rigid_objects else "compliant"
        type_label = "刚性" if object_type == "rigid" else "柔性"

        print(f"\n{'='*60}")
        print(f"  物体: {obj_name} ({type_label})")
        print(f"  标定角度: {[f'{v:.1f}°' for v in calib_pos]}")
        print(f"  抓取角度: {[f'{v:.1f}°' for v in grasp_pose]} "
              f"(标定+{ANGLE_OFFSET_DEG}°)")
        print(f"  Baseline: 纯位置, {TRIALS_PER_MODE} 次")
        print(f"  Touch:   力控自适应, {TRIALS_PER_MODE} 次")
        print(f"  冷却: 最低 {MIN_COOLDOWN//60} 分钟, 之后按 Enter 继续")
        print(f"{'='*60}")

        os.makedirs(args.output, exist_ok=True)
        ts = datetime.now().strftime('%Y%m%d_%H%M%S')

        log_b = os.path.join(args.output, f"baseline_{obj_name}_{ts}.csv")
        log_t = os.path.join(args.output, f"touch_{obj_name}_{ts}.csv")

        # ════════════════════════════════════════
        # ① BASELINE — 纯位置控制 (可选)
        # ════════════════════════════════════════
        if args.mode in ("baseline", "both"):
            print(f"\n  {'─'*50}")
            print(f"  ① BASELINE: {obj_name} — 纯位置 × {TRIALS_PER_MODE}")
            print(f"  {'─'*50}")

            logger_b = ECLogger(log_b)
            hcfg = HandConfig(name=f"baseline_{obj_name}", has_touch=False,
                              ethercat_ifname=args.interface)
            wrapper = ECHandWrapper(ifname=args.interface)
            wrapper.connect()
            ctrl = BaselineController(wrapper, CFG)
            ctrl.setup()

            try:
                ok = run_block(ctrl, f"baseline_{obj_name}", logger_b,
                               obj_name, grasp_pose, object_type,
                               TRIALS_PER_MODE, "baseline", args.step)
            finally:
                ctrl.teardown()
                logger_b.close()

            if ok == TRIALS_PER_MODE:
                done_path = os.path.join(os.path.dirname(log_b),
                                         f"DONE_{os.path.basename(log_b)}")
                os.rename(log_b, done_path)
                log_b = done_path
            print(f"  ✓ Baseline ({ok}/{TRIALS_PER_MODE}) → {log_b}")

            if not running:
                break

        # ════════════════════════════════════════
        # 冷却: 只在两种模式都跑时需要
        # ════════════════════════════════════════
        if args.mode == "both":
            print(f"\n  ⏳ 冷却中 (最低 {MIN_COOLDOWN//60} 分钟, "
                  f"到了后按 Enter 开始 Touch)...")
            cooldown_start = time.time()

            while time.time() - cooldown_start < MIN_COOLDOWN:
                elapsed = int(time.time() - cooldown_start)
                remaining = MIN_COOLDOWN - elapsed
                print(f"\r     ⏳ 已冷却 {elapsed//60}:{elapsed%60:02d}  "
                      f"还需 {remaining//60}:{remaining%60:02d}  "
                      f"(可按 Enter 查看剩余)...", end="", flush=True)
                if select.select([sys.stdin], [], [], 1.0)[0]:
                    sys.stdin.readline()
                    print(f"\r     ⏳ 已冷却 {elapsed//60}:{elapsed%60:02d}  "
                          f"还需 {remaining//60}:{remaining%60:02d}        ",
                          end="", flush=True)

            print(f"\n     ✅ 最低冷却时间到! 按 Enter 开始 Touch 模式...")
            try:
                input()
            except (EOFError, KeyboardInterrupt):
                pass
            elapsed_total = int(time.time() - cooldown_start)
            print(f"  ✓ 冷却完成 (实际 {elapsed_total//60}:{elapsed_total%60:02d})")

            if not running:
                break

        # ════════════════════════════════════════
        # ② TOUCH — 力控自适应 (可选)
        # ════════════════════════════════════════
        if args.mode in ("touch", "both"):
            print(f"\n  {'─'*50}")
            print(f"  {'①' if args.mode=='touch' else '②'} TOUCH: {obj_name}"
                  f" — 力控自适应 × {TRIALS_PER_MODE}")
            print(f"  {'─'*50}")

            logger_t = ECLogger(log_t)
            hcfg = HandConfig(name=f"touch_{obj_name}", has_touch=True,
                              ethercat_ifname=args.interface)
            wrapper = ECHandWrapper(ifname=args.interface)
            wrapper.connect()
            ctrl = TouchController(wrapper, CFG)
            ctrl.setup()

            try:
                ok = run_block(ctrl, f"touch_{obj_name}", logger_t,
                               obj_name, grasp_pose, object_type,
                               TRIALS_PER_MODE, "touch", args.step)
            finally:
                ctrl.teardown()
                logger_t.close()

            if ok == TRIALS_PER_MODE:
                done_path = os.path.join(os.path.dirname(log_t),
                                         f"DONE_{os.path.basename(log_t)}")
                os.rename(log_t, done_path)
                log_t = done_path
            print(f"  ✓ Touch ({ok}/{TRIALS_PER_MODE}) → {log_t}")

        print(f"\n  ✅ {obj_name} 实验完成")
        print(f"     Baseline: {log_b}")
        print(f"     Touch:    {log_t}")

    print(f"\n{'='*60}")
    print(f"全部实验结束")
    print(f"{'='*60}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
