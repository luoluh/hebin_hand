"""
ec_logger.py — 实验数据 CSV 记录器
===================================
记录所有 SDK 可读数据 + 控制输出。

EC Hand SDK 可读数据:
  ✅ 关节位置 [6] (handGetPositions, 度)
  ✅ 关节速度 [6] (handGetVelocities, 度/秒)
  ✅ 接触力   [5] (handGetForces, N)
  ✅ 电机电流 [5] (handGetCurrents, A)
  ✅ WKC 通信质量 (handProcess 返回值)
  ❌ 电机温度 (硬件无温度传感器)

控制输出:
  - 目标位置 [6]
  - 阻抗等级 (1/2/3)
  - 力控目标 (N·m)
"""

import csv
import os
from datetime import datetime
from typing import Dict, Any, Optional

from ec_config import CSV_COLUMNS


def _safe(arr, idx, default=""):
    """安全获取数组元素"""
    if arr is None:
        return default
    try:
        return arr[idx]
    except (IndexError, TypeError):
        return default


class ECLogger:
    """统一 CSV 数据记录器"""

    def __init__(self, filepath: str):
        self.filepath = filepath
        self._file = None
        self._writer = None
        self._open()

    def _open(self):
        os.makedirs(os.path.dirname(self.filepath), exist_ok=True)
        self._file = open(self.filepath, 'a', newline='')
        self._writer = csv.writer(self._file)
        if os.path.getsize(self.filepath) == 0:
            self._writer.writerow(CSV_COLUMNS)
            self._file.flush()

    def log_phase(
        self,
        hand_name: str,
        experiment: str,
        trial: int,
        phase: str,
        object_type: str = "none",
        snapshot: Optional[Dict[str, Any]] = None,
        note: str = "",
    ):
        """
        记录一个实验阶段的数据行。

        Args:
            hand_name:    手标识名 ("hand_touch" / "hand_notouch")
            experiment:   "press" / "grasp"
            trial:        第 N 次
            phase:        阶段名
            object_type:  "button" / "rigid" / "compliant"
            snapshot:     read_all() 返回的字典
            note:         备注
        """
        if snapshot is None:
            snapshot = {}

        target = snapshot.get("target_pos") or []
        actual = snapshot.get("actual_pos") or []
        vel    = snapshot.get("velocity") or []
        force  = snapshot.get("force") or []
        curr   = snapshot.get("current") or []

        row = [
            # 元数据
            datetime.now().strftime('%Y-%m-%d %H:%M:%S.%f')[:-3],
            hand_name,
            snapshot.get("control_mode_label", ""),
            experiment,
            trial,
            phase,
            object_type,

            # 目标位置 [6]
            _safe(target, 0), _safe(target, 1), _safe(target, 2),
            _safe(target, 3), _safe(target, 4), _safe(target, 5),

            # 实际位置 [6]
            _safe(actual, 0), _safe(actual, 1), _safe(actual, 2),
            _safe(actual, 3), _safe(actual, 4), _safe(actual, 5),

            # 速度 [6]
            _safe(vel, 0), _safe(vel, 1), _safe(vel, 2),
            _safe(vel, 3), _safe(vel, 4), _safe(vel, 5),

            # 力 [5]
            _safe(force, 0), _safe(force, 1), _safe(force, 2),
            _safe(force, 3), _safe(force, 4),

            # 电流 [5]
            _safe(curr, 0), _safe(curr, 1), _safe(curr, 2),
            _safe(curr, 3), _safe(curr, 4),

            # 控制输出
            snapshot.get("impedance_level", ""),
            snapshot.get("force_target_nm", ""),
            snapshot.get("wkc", ""),

            # 触觉控制信息
            snapshot.get("max_force", ""),
            snapshot.get("force_guard_action", ""),

            # 备注
            note,
        ]

        self._writer.writerow(row)
        self._file.flush()

    def close(self):
        if self._file:
            self._file.close()
            self._file = None

    def __del__(self):
        self.close()
