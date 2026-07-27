"""
ec_runner.py — 实验调度器
==========================
协调控制器执行统一的实验流程。

两种模式使用完全相同的动作序列:
  ① 按压按钮 (Press Button)
  ② 抓取刚性物体 (Grasp Rigid)
  ③ 抓取非刚性物体 (Grasp Compliant)

模式 A (Baseline): HAND_MODE_POSITION — 纯位置, 无触觉
模式 B (Touch):   HAND_MODE_IMPEDANCE — 阻抗控制 + 力反馈
"""

import time
from typing import List

from ec_config import CFG
from ec_logger import ECLogger


class PressTask:
    """
    按压任务。

    流程: 预备姿势 → 按下 → 释放
    """

    def __init__(
        self,
        controllers: list,
        logger: ECLogger,
        note: str = "",
        skip_prompt: bool = False,
    ):
        self.controllers = controllers
        self.logger = logger
        self.cfg = CFG
        self.note = note
        self.skip_prompt = skip_prompt

    def _wait(self, msg: str):
        if not self.skip_prompt:
            input(f"\n  ⏎ 按 Enter 开始{msg}...")

    def run(self):
        mode_labels = [c.MODE_NAME for c in self.controllers]
        print(f"\n{'='*60}")
        print(f"① 按压实验: {self.cfg.press_repetitions} 次")
        print(f"   控制模式: {', '.join(mode_labels)}")
        if self.note:
            print(f"   备注: {self.note}")
        print(f"{'='*60}")
        self._wait("按压")

        for trial in range(1, self.cfg.press_repetitions + 1):
            print(f"\n── 按压 {trial}/{self.cfg.press_repetitions} ──")

            all_phases = []
            for ctrl in self.controllers:
                mode_label = getattr(ctrl, 'MODE_NAME', 'unknown')
                print(f"  [{mode_label}] 执行中...")
                phases = ctrl.press(trial)
                all_phases.append(phases)

            for idx, phases in enumerate(all_phases):
                ctrl = self.controllers[idx]
                hand_name = ctrl.w.cfg.name if hasattr(ctrl.w, 'cfg') else f"hand_{idx}"
                for phase_name, snapshot in phases:
                    self.logger.log_phase(
                        hand_name=hand_name,
                        experiment="press",
                        trial=trial,
                        phase=phase_name,
                        object_type="button",
                        snapshot=snapshot,
                        note=self.note,
                    )

            if trial < self.cfg.press_repetitions:
                time.sleep(self.cfg.press_interval)

            print(f"  ✓ 按压 {trial} 完成")

        print(f"\n✓ 按压实验结束")


class GraspTask:
    """
    抓取任务。

    对刚性物体和非刚性物体各执行 N 次。
    流程: 张开 → 闭合抓取 → 保持 → 释放
    """

    def __init__(
        self,
        controllers: list,
        logger: ECLogger,
        note: str = "",
        skip_prompt: bool = False,
    ):
        self.controllers = controllers
        self.logger = logger
        self.cfg = CFG
        self.note = note
        self.skip_prompt = skip_prompt

    def _wait(self, msg: str):
        if not self.skip_prompt:
            input(f"\n  ⏎ 按 Enter 开始{msg}...")

    def run(self):
        objects = [
            ("rigid", "刚性物体"),
            ("compliant", "非刚性/柔性物体"),
        ]

        mode_labels = [c.MODE_NAME for c in self.controllers]

        for obj_idx, (obj_type, obj_label) in enumerate(objects):
            task_num = "②" if obj_idx == 0 else "③"
            print(f"\n{'='*60}")
            print(f"{task_num} 抓取实验: {obj_label} × {self.cfg.grasp_repetitions} 次")
            print(f"   控制模式: {', '.join(mode_labels)}")
            if self.note:
                print(f"   备注: {self.note}")
            print(f"{'='*60}")

            prompt_msg = f"抓取{obj_label}" if obj_idx == 0 else f"换为{obj_label}后继续"
            self._wait(prompt_msg)

            for trial in range(1, self.cfg.grasp_repetitions + 1):
                # 每 5 次暂停换物体
                if trial > 1 and (trial - 1) % 5 == 0:
                    print(f"\n  ── 已完成 {(trial - 1)} 次抓{obj_label}，请更换物体 ──")
                    self._wait(f"继续抓{obj_label}")

                print(f"\n── 抓取 {obj_label} {trial}/{self.cfg.grasp_repetitions} ──")

                all_phases = []
                for ctrl in self.controllers:
                    mode_label = getattr(ctrl, 'MODE_NAME', 'unknown')
                    print(f"  [{mode_label}] 执行中...")
                    phases = ctrl.grasp(trial, obj_type)
                    all_phases.append(phases)

                for idx, phases in enumerate(all_phases):
                    ctrl = self.controllers[idx]
                    hand_name = ctrl.w.cfg.name if hasattr(ctrl.w, 'cfg') else f"hand_{idx}"
                    for phase_name, snapshot in phases:
                        self.logger.log_phase(
                            hand_name=hand_name,
                            experiment="grasp",
                            trial=trial,
                            phase=phase_name,
                            object_type=obj_type,
                            snapshot=snapshot,
                            note=self.note,
                        )

                if trial < self.cfg.grasp_repetitions:
                    time.sleep(0.5)

                print(f"  ✓ 抓取 {obj_label} {trial} 完成")

        print(f"\n✓ 抓取实验结束")
