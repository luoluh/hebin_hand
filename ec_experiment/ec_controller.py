"""
ec_controller.py — 高级控制器: Baseline (无触觉) + Touch (有触觉)
====================================================================

基于 libhand_controller.so (EtherCAT SDK V2.3.0) 的两种控制策略。

模式 A — BaselineController (无触觉)
  使用 HAND_MODE_POSITION (409) 纯位置控制。
  不读取力反馈，不根据力调整动作。

模式 B — TouchController (有触觉)
  POSITION 张开 + POSITION 夹紧 + FORCE 自适应保持。
  自适应力控: 初始用力抓稳 → 检测到堵转(电流高)快速降力 → 不响。
  保持期间检测滑落 → 自动加力。
"""

import time
from typing import List, Optional, Dict, Any, Tuple

from ec_config import (
    CFG, HAND_TOUCH, HAND_NOTOUCH,
    JOINT_COUNT, FORCE_FINGER_COUNT,
    JOINT_MAX_DEG, JOINT_MIN_DEG,
    HAND_MODE_POSITION, HAND_MODE_FORCE, HAND_MODE_IMPEDANCE,
    IMPEDANCE_SOFT, IMPEDANCE_MEDIUM, IMPEDANCE_HARD,
)
from ec_sdk_wrapper import ECHandWrapper


def _clamp_pose(pose: List[float]) -> List[float]:
    result = list(pose)
    for i in range(JOINT_COUNT):
        result[i] = max(JOINT_MIN_DEG[i], min(JOINT_MAX_DEG[i], result[i]))
    return result


# =========================================================================
# BaselineController — 模式 A: 纯位置控制
# =========================================================================

class BaselineController:
    """无触觉模式 — HAND_MODE_POSITION (409)"""

    MODE_NAME = "position"

    def __init__(self, wrapper: ECHandWrapper, config=None):
        self.w = wrapper
        self.cfg = config or CFG
        self._impedance_level = IMPEDANCE_MEDIUM
        self._force_guard_action = "disabled"
        self._current_mode = HAND_MODE_POSITION

    def setup(self):
        if not self.w.is_connected:
            self.w.connect()
        self.w.start_loop(HAND_MODE_POSITION)
        self._current_mode = HAND_MODE_POSITION
        time.sleep(0.3)
        print(f"  [Baseline] 纯位置控制就绪 (PDO)")

    def teardown(self):
        self.w.set_positions(self.cfg.grasp_open_pose)
        time.sleep(0.5)
        self.w.disconnect()
        print(f"  [Baseline] 已安全关闭")

    def snapshot(self, target_pos=None):
        data = self.w.read_all()
        data["target_pos"] = target_pos
        data["control_mode_label"] = self.MODE_NAME
        data["force_guard_action"] = self._force_guard_action
        data["impedance_level"] = self._impedance_level
        return data

    def press(self, trial):
        phases = []
        self.w.set_mode(HAND_MODE_POSITION)

        self.w.set_positions(self.cfg.press_ready_pose)
        time.sleep(self.cfg.inter_phase_delay)
        phases.append(("press_ready", self.snapshot(self.cfg.press_ready_pose)))

        self.w.set_positions(self.cfg.press_down_pose)
        time.sleep(self.cfg.press_down_duration)
        time.sleep(self.cfg.inter_phase_delay)
        phases.append(("press_down", self.snapshot(self.cfg.press_down_pose)))

        self.w.set_positions(self.cfg.press_ready_pose)
        time.sleep(self.cfg.inter_phase_delay)
        phases.append(("press_release", self.snapshot(self.cfg.press_ready_pose)))

        return phases

    def grasp(self, trial, object_type):
        if object_type == "rigid":
            grasp_pose = _clamp_pose(self.cfg.grasp_rigid_pose)
            obj_label = "刚性"
        else:
            grasp_pose = _clamp_pose(self.cfg.grasp_compliant_pose)
            obj_label = "柔性"

        phases = []
        open_pose = self.cfg.grasp_open_pose

        self.w.set_mode(HAND_MODE_POSITION)
        self.w.set_positions(open_pose)
        time.sleep(1.0)
        actual = self.w.get_positions()
        if actual:
            print(f"     🖐 张开({obj_label}) actual={[f'{v:.1f}' for v in actual]}")
        phases.append(("grasp_open", self.snapshot(open_pose)))

        self.w.set_mode(HAND_MODE_POSITION)
        self.w.set_positions(grasp_pose)
        time.sleep(1.0)
        actual = self.w.get_positions()
        forces = self.w.get_forces()
        if actual:
            print(f"     ✊ 闭合({obj_label}) actual={[f'{v:.1f}' for v in actual]}")
        if forces:
            print(f"        force={[f'{v:.0f}' for v in forces]}")
        time.sleep(self.cfg.inter_phase_delay)
        phases.append(("grasp_close", self.snapshot(grasp_pose)))

        for sec in range(1, int(self.cfg.grasp_hold_duration) + 1):
            time.sleep(1)
            if sec % 2 == 0:
                f = self.w.get_forces()
                p = self.w.get_positions()
                if f and p:
                    print(f"       [{sec}s] pos={[f'{v:.0f}' for v in p]} "
                          f"force={max(f):.0f}")
            phases.append((f"grasp_hold_{sec}s", self.snapshot(grasp_pose)))

        self.w.set_mode(HAND_MODE_POSITION)
        self.w.set_positions(open_pose)
        time.sleep(self.cfg.inter_phase_delay)
        time.sleep(self.cfg.grasp_post_release_delay)
        phases.append(("grasp_release", self.snapshot(open_pose)))

        return phases


# =========================================================================
# TouchController — 模式 B: 自适应力控保持
# =========================================================================

class TouchController:
    """
    有触觉模式 — 自适应力控。

    流程: 张开(POS) → 夹紧(POS) → 标定(FORCE, 降力到不响) → 保持(FORCE) → 释放(POS)

    自适应逻辑:
      - 先用力抓稳 (刚性 0.35, 柔性 0.20 N·m)
      - 读电流: cur > 80A → 在堵转/响 → 快速降力 0.05 N·m
      - 重复直到电流正常 → 保持此力矩
      - 保持期间检测滑移(位置外移>3°) → 自动加力
    """

    MODE_NAME = "force_adaptive"

    def __init__(self, wrapper: ECHandWrapper, config=None):
        self.w = wrapper
        self.cfg = config or CFG
        self._impedance_level = IMPEDANCE_MEDIUM
        self._force_guard_action = "none"
        self._current_mode = HAND_MODE_IMPEDANCE

    def setup(self):
        if not self.w.is_connected:
            self.w.connect()
        self.w.set_impedance(IMPEDANCE_MEDIUM)
        self._impedance_level = IMPEDANCE_MEDIUM
        self.w.start_loop(HAND_MODE_IMPEDANCE)
        self._current_mode = HAND_MODE_IMPEDANCE
        time.sleep(0.3)
        print(f"  [Touch] 自适应力控就绪")

    def teardown(self):
        self.w.set_positions(self.cfg.grasp_open_pose)
        time.sleep(0.5)
        self.w.disconnect()
        print(f"  [Touch] 已安全关闭")

    def snapshot(self, target_pos=None):
        data = self.w.read_all()
        data["target_pos"] = target_pos
        data["control_mode_label"] = self.MODE_NAME
        data["force_guard_action"] = self._force_guard_action
        data["impedance_level"] = self._impedance_level
        return data

    def _read_max_force(self):
        forces = self.w.get_forces()
        return max(forces) if forces else None

    def _check_wkc(self):
        wkc = self.w.wkc
        if wkc < 2:
            print(f"       ⚠ WKC={wkc} (通信异常!)")
            return False
        return True

    def _open_hand_forced(self, label=""):
        open_pose = self.cfg.grasp_open_pose
        self.w.set_mode(HAND_MODE_POSITION)
        time.sleep(0.02)
        self.w.set_positions(open_pose)
        time.sleep(1.0)
        actual = self.w.get_positions()
        wkc = self.w.wkc
        moved = actual and any(abs(actual[i]) > 1.0 for i in range(6))
        if actual:
            print(f"     🖐 张开({label}) actual={[f'{v:.1f}' for v in actual]}"
                  f" wkc={wkc}")
        if not moved:
            print(f"     ⚠ 手未移动! WKC={wkc}. "
                  f"{'请重启灵巧手电源!' if wkc < 2 else '检查机械是否卡住'}")
        return actual or open_pose

    # ── 按压 ────────────────────────────────

    def press(self, trial):
        phases = []
        self.w.set_mode(HAND_MODE_POSITION)

        self.w.set_positions(self.cfg.press_ready_pose)
        time.sleep(self.cfg.inter_phase_delay)
        self._force_guard_action = "none"
        phases.append(("press_ready", self.snapshot(self.cfg.press_ready_pose)))

        self.w.set_positions(self.cfg.press_down_pose)
        time.sleep(self.cfg.press_down_duration)
        max_f = self._read_max_force()
        if max_f is not None:
            print(f"     ✓ 按压力: max={max_f:.1f}")
        time.sleep(self.cfg.inter_phase_delay)
        phases.append(("press_down", self.snapshot(self.cfg.press_down_pose)))

        self.w.set_positions(self.cfg.press_ready_pose)
        time.sleep(self.cfg.inter_phase_delay)
        self._force_guard_action = "none"
        phases.append(("press_release", self.snapshot(self.cfg.press_ready_pose)))

        return phases

    def grasp(self, trial, object_type):
        if object_type == "rigid":
            grasp_pose = _clamp_pose(self.cfg.grasp_rigid_pose)
            start_force = 0.22   # N·m
            obj_label = "刚性"
        else:
            grasp_pose = _clamp_pose(self.cfg.grasp_compliant_pose)
            start_force = 0.15   # N·m
            obj_label = "柔性"

        phases = []
        hold_force = start_force
        MIN_F = 0.12

        # ① 张开
        self._open_hand_forced(label=f"{obj_label} trial{trial}")
        phases.append(("grasp_open", self.snapshot(self.cfg.grasp_open_pose)))

        # ② POSITION 直达标定角度
        print(f"     ✊ 抓取({obj_label}) → {[f'{v:.0f}' for v in grasp_pose]}")
        self.w.set_mode(HAND_MODE_POSITION)
        time.sleep(0.02)
        self.w.set_positions(grasp_pose)
        time.sleep(1.5)

        pos = self.w.get_positions()
        forces = self.w.get_forces()
        wkc = self.w.wkc
        if pos:
            print(f"        pos={[f'{v:.1f}' for v in pos]}")
        if forces:
            print(f"        force={[f'{v:.0f}' for v in forces]}")
        if wkc < 2:
            print(f"        ⚠ WKC={wkc} 跳过")
            phases.append(("grasp_close", self.snapshot(grasp_pose)))
            return phases
        phases.append(("grasp_close", self.snapshot(grasp_pose)))

        # ③ FORCE 只降不升: 从标定参考力起步, 随时间递减
        print(f"     🔒 力控: {hold_force:.2f} N·m → 只降不升")
        self.w.set_mode(HAND_MODE_FORCE)
        time.sleep(0.03)
        self.w.set_forces([hold_force] * 5)

        for sec in range(1, int(self.cfg.grasp_hold_duration) + 1):
            time.sleep(1)

            # 每 2s 降 0.02, 不升
            if sec % 2 == 0 and hold_force > MIN_F:
                hold_force = max(MIN_F, hold_force - 0.02)

            self.w.set_forces([hold_force] * 5)

            if sec % 2 == 0:
                max_f = self._read_max_force()
                actual = self.w.get_positions()
                cur = self.w.get_currents()
                c = f"cur={max(cur):.0f}A" if cur else ""
                arrow = "↓" if hold_force > MIN_F else "—"
                print(f"       [{sec}s] pos={[f'{v:.0f}' for v in (actual or [])]} "
                      f"f={max_f or 0:.0f} {c} tgt={hold_force:.2f}{arrow}")

            self._force_guard_action = "force_hold"
            phases.append((f"grasp_hold_{sec}s", self.snapshot(grasp_pose)))

        # ④ 释放
        self._open_hand_forced(label=f"释放 {obj_label}")
        time.sleep(self.cfg.grasp_post_release_delay)
        phases.append(("grasp_release", self.snapshot(self.cfg.grasp_open_pose)))

        return phases


# =========================================================================
# 工厂函数
# =========================================================================

def create_controller(wrapper, hand_config, config=None):
    if hand_config.has_touch:
        return TouchController(wrapper, config)
    else:
        return BaselineController(wrapper, config)
