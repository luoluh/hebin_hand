#!/usr/bin/env python3
"""
合滨智能灵巧手 (EC Hand) — 触觉 vs 无触觉 对比实验
======================================================

SDK: libhand_controller.so V2.3.0 (EtherCAT SOEM, SM 同步模式)

实验流程:

  当 --mode both (默认) 时，两种模式在同一只手上**顺序执行**:
    先 → 模式 A (Baseline): 纯位置控制, 无触觉
    后 → 模式 B (Touch):   阻抗控制 + 力反馈, 有触觉

  每次运行前会打印清晰的分隔线告知当前模式。

  ① 按压按钮  → ② 抓取刚性物体  → ③ 抓取非刚性物体

  控制台实时显示:
    [position]   = 模式 A (Baseline/无触觉)
    [impedance]  = 模式 B (Touch/有触觉)

  CSV 日志中 control_mode 列记录:
    "position"   = 模式 A
    "impedance"  = 模式 B

用法:
  # 对比测试 (先 Baseline 后 Touch, 顺序执行)
  sudo python3 ec_main.py

  # 只跑触觉模式
  sudo python3 ec_main.py --mode touch

  # 只跑无触觉模式
  sudo python3 ec_main.py --mode baseline

  # 只做抓取
  sudo python3 ec_main.py --experiment grasp

  # 指定网口
  sudo python3 ec_main.py --interface eth0

  # 跳过确认, 加备注
  sudo python3 ec_main.py --yes --explain "第一次预实验"
"""

import argparse
import os
import sys
import time
from datetime import datetime

from ec_config import (
    CFG, HAND_TOUCH, HAND_NOTOUCH, HandConfig,
)
from ec_sdk_wrapper import ECHandWrapper
from ec_controller import BaselineController, TouchController
from ec_runner import PressTask, GraspTask
from ec_logger import ECLogger


def run_one_mode(
    hand_cfg: HandConfig,
    logger: ECLogger,
    experiment: str,
    note: str,
    skip_prompt: bool,
    skip_press: bool,
):
    """
    运行一个完整的实验模式 (单次连接→实验→断开)。

    Args:
        hand_cfg: 手配置 (含 has_touch 决定控制器类型)
        logger: 共享的 CSV 记录器
        experiment: "press" / "grasp" / "all"
        note: 备注
        skip_prompt: 跳过所有确认
        skip_press: 跳过按压
    """
    mode_label = "触觉(阻抗+力反馈)" if hand_cfg.has_touch else "无触觉(纯位置)"
    mode_tag = "impedance" if hand_cfg.has_touch else "position"

    # ── 打印模式分隔线 ──
    print(f"\n{'#'*60}")
    print(f"#  模式: {mode_label}")
    print(f"#  控制: {'HAND_MODE_IMPEDANCE (403)' if hand_cfg.has_touch else 'HAND_MODE_POSITION (409)'}")
    print(f"#  标签: [{mode_tag}]")
    print(f"{'#'*60}")

    # ── 连接 ──
    wrapper = ECHandWrapper(
        ifname=hand_cfg.ethercat_ifname,
        slave_id=hand_cfg.slave_id,
    )
    wrapper.connect()

    # ── 创建控制器 ──
    if hand_cfg.has_touch:
        ctrl = TouchController(wrapper, CFG)
    else:
        ctrl = BaselineController(wrapper, CFG)

    ctrl.setup()

    # ── 确认 (对比模式时在模式切换处提示) ──
    if not skip_prompt:
        print()
        input(f"⏎ 按 Enter 开始 [{mode_tag}] 实验...")

    # ── 执行 ──
    try:
        # ① 按压按钮
        if experiment in ("press", "all") and not skip_press:
            PressTask([ctrl], logger, note=note, skip_prompt=skip_prompt).run()

        # ② + ③ 抓取
        if experiment in ("grasp", "all"):
            GraspTask([ctrl], logger, note=note, skip_prompt=skip_prompt).run()

    finally:
        # ── 安全关闭 ──
        print(f"\n  关闭 [{mode_tag}] ...")
        ctrl.teardown()
        print(f"  [{mode_tag}] 已安全关闭")


def main():
    parser = argparse.ArgumentParser(
        description="合滨智能灵巧手 (EC Hand) — 触觉 vs 无触觉 对比实验",
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )

    parser.add_argument(
        "--mode", choices=["touch", "baseline", "both"], default="both",
        help="控制模式: touch=带触觉(阻抗) | baseline=无触觉(纯位置) | both=先后对比 (默认)")
    parser.add_argument(
        "--interface", type=str, default="enp0s31f6",
        help="EtherCAT 网口名 (默认 enp0s31f6)")

    parser.add_argument(
        "--experiment", choices=["press", "grasp", "all"], default="all",
        help="press=按压 | grasp=抓取 | all=全部 (默认)")
    parser.add_argument("--repetitions", type=int, default=None,
                        help="覆盖重复次数")

    parser.add_argument("--output", default="logs", help="日志目录")
    parser.add_argument("--explain", type=str, default="", help="实验备注")
    parser.add_argument("--dry-run", action="store_true", help="仅测试")
    parser.add_argument("--yes", "-y", action="store_true", help="跳过确认")
    parser.add_argument("--skip-press", action="store_true", help="跳过按压")

    args = parser.parse_args()

    # ── 构建要运行的模式列表 ──
    modes_to_run = []
    if args.mode in ("baseline", "both"):
        modes_to_run.append(HandConfig(
            name="hand_notouch",
            has_touch=False,
            slave_id=1,
            ethercat_ifname=args.interface,
        ))
    if args.mode in ("touch", "both"):
        modes_to_run.append(HandConfig(
            name="hand_touch",
            has_touch=True,
            slave_id=1,
            ethercat_ifname=args.interface,
        ))

    # ── 覆盖重复次数 ──
    if args.repetitions is not None:
        CFG.press_repetitions = args.repetitions
        CFG.grasp_repetitions = args.repetitions

    # ── 打印总览 ──
    print(f"\n{'='*60}")
    print(f"合滨智能灵巧手 (EC Hand) 触觉对比实验")
    print(f"SDK: libhand_controller.so V2.3.0 (EtherCAT SOEM)")
    print(f"{'='*60}")
    print(f"  网口: {args.interface}")
    print(f"  运行模式数: {len(modes_to_run)}")
    for i, h in enumerate(modes_to_run):
        label = "触觉(阻抗+力反馈) [impedance]" if h.has_touch else "无触觉(纯位置) [position]"
        order = "先" if i == 0 else "后"
        print(f"    {order}运行: {label}")
    print(f"  实验: {args.experiment}")
    print(f"  按压 ×{CFG.press_repetitions}  |  抓取 ×{CFG.grasp_repetitions}/种")
    if args.mode in ("touch", "both"):
        print(f"  刚性/柔性阻抗: {CFG.impedance_rigid}/{CFG.impedance_compliant}")
        print(f"  力传感器: 记录到CSV (N, ÷10), 不用于实时控制")
    print(f"{'='*60}")

    if args.dry_run:
        print("\n⚠ DRY-RUN 模式 — 不会连接硬件\n")

    # ── 日志 ──
    os.makedirs(args.output, exist_ok=True)
    log_path = os.path.join(
        args.output,
        f"ec_experiment_{datetime.now().strftime('%Y%m%d_%H%M%S')}.csv"
    )
    logger = ECLogger(log_path)
    print(f"  日志: {log_path}")

    if not args.yes and not args.dry_run and len(modes_to_run) > 1:
        print(f"\n  ⚠ 两种模式将顺序执行 (先 Baseline 后 Touch)")
        print(f"  每次模式切换会自动断开+重连")

    # ── 顺序执行每个模式 ──
    note = args.explain
    skip = args.yes or args.dry_run

    for idx, hand_cfg in enumerate(modes_to_run):
        if idx > 0:
            # 模式间短暂停顿
            print(f"\n  ⏳ 等待 3 秒后切换模式...")
            time.sleep(3)

        try:
            run_one_mode(
                hand_cfg=hand_cfg,
                logger=logger,
                experiment=args.experiment,
                note=note,
                skip_prompt=skip,
                skip_press=args.skip_press,
            )
        except KeyboardInterrupt:
            print("\n\n用户中断")
            break
        except Exception as e:
            print(f"\n[{hand_cfg.name}] 错误: {e}")
            import traceback
            traceback.print_exc()
            # 继续下一个模式
            continue

    logger.close()
    print(f"\n{'='*60}")
    print(f"全部实验完成 → {log_path}")
    print(f"{'='*60}")

    return 0


if __name__ == "__main__":
    sys.exit(main())
