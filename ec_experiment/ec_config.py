"""
ec_config.py — 合滨智能灵巧手 (EC Hand) 触觉 vs 无触觉 对比实验配置
======================================================================

SDK: libhand_controller.so (EtherCAT SOEM 主站, SM 同步模式, V2.3.0)

原生支持的控制模式:
  HAND_MODE_POSITION  (409) — PID 位置控制
  HAND_MODE_FORCE     (402) — PD 力控制 (0.12~0.5 N·m, 5指)
  HAND_MODE_IMPEDANCE (403) — PD 阻抗控制 (3 等级: 软/中/硬)

可读传感器:
  handGetPositions()   — [6] 实际角度 (度)
  handGetVelocities()  — [6] 实际速度 (度/秒)
  handGetForces()      — [5] 实际力 (N) — 拇指弯曲+四指, 无拇指侧摆
  handGetCurrents()    — [5] 实际电流 (A)
  handProcess() 返回值  — WKC 通信质量

不可用:
  ❌ 电机温度 — 硬件无温度传感器
  ❌ 速度设置 — SDK 无 handSetSpeed()

关节定义 (EC Hand):
  [0] 拇指弯曲  0~60°
  [1] 食指弯曲  0~75°
  [2] 中指弯曲  0~75°
  [3] 无名指弯曲 0~75°
  [4] 小指弯曲  0~75°
  [5] 拇指侧摆  0~60°
"""

from dataclasses import dataclass, field
from typing import List

# =========================================================================
# 手部配置
# =========================================================================

@dataclass
class HandConfig:
    """单只手的实验配置"""
    name: str                           # 标识名
    has_touch: bool = True              # True=触觉(阻抗) / False=无触觉(纯位置)
    slave_id: int = 1                   # EtherCAT 从站 ID
    ethercat_ifname: str = "enp0s31f6"  # 网卡名

HAND_TOUCH   = HandConfig(name="hand_touch",   has_touch=True)
HAND_NOTOUCH = HandConfig(name="hand_notouch", has_touch=False)

# =========================================================================
# 关节定义 (EC Hand)
# =========================================================================

JOINT_COUNT = 6

JOINT_NAMES = [
    "thumb_bend",     # [0] 拇指弯曲   0~60°
    "index_bend",     # [1] 食指弯曲   0~75°
    "middle_bend",    # [2] 中指弯曲   0~75°
    "ring_bend",      # [3] 无名指弯曲 0~75°
    "pinky_bend",     # [4] 小指弯曲   0~75°
    "thumb_yaw",      # [5] 拇指侧摆   0~60°
]

JOINT_MAX_DEG = [60.0, 75.0, 75.0, 75.0, 75.0, 60.0]
JOINT_MIN_DEG = [0.0] * 6

# 力控仅 5 指 (拇指侧摆关节无力控)
FORCE_FINGER_COUNT = 5
FORCE_FINGER_NAMES = ["thumb", "index", "middle", "ring", "pinky"]

# =========================================================================
# SDK 常量
# =========================================================================

HAND_MODE_POSITION   = 409   # PID 位置控制
HAND_MODE_FORCE      = 402   # PD 力控制
HAND_MODE_IMPEDANCE  = 403   # PD 阻抗控制

IMPEDANCE_SOFT   = 1   # 软 — 高柔顺
IMPEDANCE_MEDIUM = 2   # 中 — 平衡
IMPEDANCE_HARD   = 3   # 硬 — 高刚性

# 力控范围 (N·m)
FORCE_MIN_NM = 0.12
FORCE_MAX_NM = 0.5

# =========================================================================
# 预设姿势 (EC Hand 度数)
# =========================================================================

# 全张开: 0° = 完全伸直
POSE_FULL_OPEN = [0.0, 0.0, 0.0, 0.0, 0.0, 0.0]

# 全握拳: 拇指弯曲 42°, 四指 75°, 拇指侧摆 57°
POSE_FULL_FIST = [42.0, 75.0, 75.0, 75.0, 75.0, 57.0]

# ── 按压任务姿势 ──
# 按压预备: 食指伸出(~10°)，其余半握
POSE_PRESS_READY = [25.0, 10.0, 45.0, 45.0, 45.0, 30.0]

# 按压按下: 食指弯曲(~50°)模拟按下按钮
POSE_PRESS_DOWN  = [25.0, 50.0, 50.0, 50.0, 50.0, 30.0]

# ── 抓取任务姿势 ──
# 抓取前张开
POSE_GRASP_OPEN  = [5.0, 5.0, 5.0, 5.0, 5.0, 5.0]

# 刚性物体抓取 (适中 — 位置模式会强行到位, 阻抗模式停在接触面)
POSE_GRASP_RIGID = [35.0, 60.0, 60.0, 60.0, 60.0, 40.0]

# 非刚性/柔性物体抓取 (收拢贴掌 — 手指大幅度闭合包络物体)
# 阻抗 SOFT 模式下会轻柔包裹而不压坏
POSE_GRASP_COMPLIANT = [20.0, 65.0, 65.0, 65.0, 65.0, 30.0]

# =========================================================================
# 实验参数
# =========================================================================

@dataclass
class ExperimentConfig:
    """实验流程参数"""

    # ── 按压任务 ──
    press_repetitions: int = 5
    press_ready_pose: List[float] = field(
        default_factory=lambda: list(POSE_PRESS_READY))
    press_down_pose: List[float] = field(
        default_factory=lambda: list(POSE_PRESS_DOWN))
    press_down_duration: float = 0.5       # 按下保持 (s)
    press_interval: float = 1.0

    # ── 抓取任务 ──
    grasp_repetitions: int = 3
    grasp_open_pose: List[float] = field(
        default_factory=lambda: list(POSE_GRASP_OPEN))
    grasp_rigid_pose: List[float] = field(
        default_factory=lambda: list(POSE_GRASP_RIGID))
    grasp_compliant_pose: List[float] = field(
        default_factory=lambda: list(POSE_GRASP_COMPLIANT))
    grasp_hold_duration: float = 10.0     # 保持 (s)
    grasp_post_release_delay: float = 1.0

    # ── 触觉力反馈参数 (仅记录, 不用于控制) ──
    # API 手册: handGetForces() → int16 ÷ 10 → N (牛顿)
    # 注意: 实际读数精度可能因固件版本而异, 需通过诊断工具标定
    force_monitor_interval: float = 0.05    # 力读取间隔 (s)

    # ── 阻抗参数 (触觉模式使用) ──
    impedance_rigid: int = IMPEDANCE_MEDIUM  # 刚性物 — 中等阻抗
    impedance_compliant: int = IMPEDANCE_SOFT  # 柔性物 — 软阻抗

    # ── 延迟 ──
    inter_phase_delay: float = 1.0
    control_cycle_us: int = 1000            # 控制周期 (μs)

    # ── EtherCAT ──
    ethercat_ifname: str = "enp0s31f6"


# 全局实验配置
CFG = ExperimentConfig()


# =========================================================================
# CSV 日志列 (所有 SDK 可读数据 + 控制输出)
# =========================================================================

CSV_COLUMNS = [
    # 元数据
    "timestamp",
    "hand_name",
    "control_mode",           # "position" / "impedance" / "force"
    "experiment",             # "press" / "grasp"
    "trial",
    "phase",
    "object_type",            # "button" / "rigid" / "compliant"

    # 目标位置 [6] (度)
    "target_pos_0_thumb_bend",
    "target_pos_1_index",
    "target_pos_2_middle",
    "target_pos_3_ring",
    "target_pos_4_pinky",
    "target_pos_5_thumb_yaw",

    # 实际位置 [6] (度)
    "actual_pos_0_thumb_bend",
    "actual_pos_1_index",
    "actual_pos_2_middle",
    "actual_pos_3_ring",
    "actual_pos_4_pinky",
    "actual_pos_5_thumb_yaw",

    # 实际速度 [6] (度/秒)
    "velocity_0_thumb_bend",
    "velocity_1_index",
    "velocity_2_middle",
    "velocity_3_ring",
    "velocity_4_pinky",
    "velocity_5_thumb_yaw",

    # 实际力 [5] (N) — 拇指弯曲 + 四指
    "force_0_thumb",
    "force_1_index",
    "force_2_middle",
    "force_3_ring",
    "force_4_pinky",

    # 电机电流 [5] (A)
    "current_0_thumb",
    "current_1_index",
    "current_2_middle",
    "current_3_ring",
    "current_4_pinky",

    # 控制输出
    "impedance_level",        # 当前阻抗等级 (1/2/3, 仅阻抗模式)
    "force_target_nm",        # 力控目标 (N·m, 仅力控模式)
    "wkc",                    # Working counter (通信质量)

    # 触觉控制信息
    "max_force_N",            # 当前最大力
    "force_guard_action",     # ForceGuard 动作

    # 备注
    "note",
]
