"""
ec_sdk_wrapper.py — libhand_controller.so ctypes 封装
======================================================
封装合滨智能灵巧手 EtherCAT C SDK，提供 Python 控制接口。

SDK 版本: V2.3.0, SM 同步模式, 1ms 控制周期.

模式:
  HAND_MODE_POSITION  (409) — PID 位置控制
  HAND_MODE_FORCE     (402) — PD 力控制
  HAND_MODE_IMPEDANCE (403) — PD 阻抗控制

传感器 (通过 handProcess 后读取):
  handGetPositions()   → [6] float 实际角度 (度)
  handGetVelocities()  → [6] float 实际速度 (度/秒)
  handGetForces()      → [5] float 接触力 (N)
  handGetCurrents()    → [5] float 电机电流 (A)
  handProcess() 返回值  → int WKC (正常=2)
"""

import ctypes
import os
import time
import threading
from ctypes import (
    c_void_p, c_char_p, c_int, c_float, c_bool,
    POINTER, CDLL, RTLD_GLOBAL, cast,
)
from typing import List, Optional, Dict, Any

# =========================================================================
# 加载动态库
# =========================================================================

_SDK_DIR = os.path.dirname(os.path.abspath(__file__))
_PROJ_DIR = os.path.dirname(_SDK_DIR)
_LIB_DIR = os.path.join(_PROJ_DIR, "lib")
_SOEM_LIB_DIR = os.path.join(_PROJ_DIR, "soem_deps", "lib")

# 更新 LD_LIBRARY_PATH
_paths = [_LIB_DIR, _SOEM_LIB_DIR]
_existing = os.environ.get("LD_LIBRARY_PATH", "")
if _existing:
    _paths.extend(_existing.split(":"))
os.environ["LD_LIBRARY_PATH"] = ":".join(p for p in _paths if p)

# 先加载 SOEM 依赖
CDLL(os.path.join(_SOEM_LIB_DIR, "libsoem.so"), mode=RTLD_GLOBAL)

# 加载手控制器库
_lib = CDLL(os.path.join(_LIB_DIR, "libhand_controller.so"), mode=RTLD_GLOBAL)

# =========================================================================
# SDK 常量
# =========================================================================

HAND_MODE_POSITION   = 409
HAND_MODE_FORCE      = 402
HAND_MODE_IMPEDANCE  = 403

IMPEDANCE_SOFT   = 1
IMPEDANCE_MEDIUM = 2
IMPEDANCE_HARD   = 3

HAND_OK = 0

# =========================================================================
# 函数签名绑定 — 使用 POINTER(c_float) 匹配 C 的 float*
# =========================================================================

# 初始化/关闭
_lib.handInit.argtypes = [c_char_p, c_int]
_lib.handInit.restype = c_void_p

_lib.handClose.argtypes = [c_void_p]
_lib.handClose.restype = None

_lib.handIsOperational.argtypes = [c_void_p]
_lib.handIsOperational.restype = c_bool

# 模式控制
_lib.handInitMode.argtypes = [c_void_p, c_int]
_lib.handInitMode.restype = c_int

_lib.handSetMode.argtypes = [c_void_p, c_int]
_lib.handSetMode.restype = c_int

# 设置目标 — float* → POINTER(c_float)
_lib.handSetPositions.argtypes = [c_void_p, POINTER(c_float)]
_lib.handSetPositions.restype = c_int

_lib.handSetForces.argtypes = [c_void_p, POINTER(c_float)]
_lib.handSetForces.restype = c_int

# 收发数据
_lib.handProcess.argtypes = [c_void_p]
_lib.handProcess.restype = c_int

# 读取传感器 — float* → POINTER(c_float)
_lib.handGetPositions.argtypes = [c_void_p, POINTER(c_float)]
_lib.handGetPositions.restype = c_int

_lib.handGetVelocities.argtypes = [c_void_p, POINTER(c_float)]
_lib.handGetVelocities.restype = c_int

_lib.handGetForces.argtypes = [c_void_p, POINTER(c_float)]
_lib.handGetForces.restype = c_int

_lib.handGetCurrents.argtypes = [c_void_p, POINTER(c_float)]
_lib.handGetCurrents.restype = c_int

# 阻抗控制
_lib.setImpedanceMode.argtypes = [c_void_p, c_int]
_lib.setImpedanceMode.restype = c_int

# 错误/状态
_lib.handGetError.argtypes = [c_void_p]
_lib.handGetError.restype = c_char_p

_lib.handGetSlaveCount.argtypes = [c_void_p]
_lib.handGetSlaveCount.restype = c_int

_lib.clearHandError.argtypes = [c_void_p]
_lib.clearHandError.restype = c_int


# =========================================================================
# Python 封装
# =========================================================================

class ECHandWrapper:
    """
    libhand_controller.so 的 Python 线程安全包装。
    后台线程维持 1ms 控制周期: handSetMode (PDO) + handProcess。
    """

    def __init__(self, ifname: str = "enp0s31f6", slave_id: int = 1):
        self.ifname = ifname
        self.slave_id = slave_id
        self._handle: Optional[c_void_p] = None
        self._running = False
        self._thread: Optional[threading.Thread] = None
        self._lock = threading.Lock()

        # 当前控制状态
        self._current_mode: int = HAND_MODE_POSITION
        self._impedance_level: int = IMPEDANCE_MEDIUM
        self._wkc: int = 0

    # ═══════════════════════════════════════════════════════════
    # 连接管理
    # ═══════════════════════════════════════════════════════════

    def connect(self):
        """初始化 EtherCAT 通信"""
        if self._handle is not None:
            return

        self._handle = _lib.handInit(self.ifname.encode(), self.slave_id)
        if not self._handle:
            err = _lib.handGetError(None)
            err_msg = err.decode() if err else "unknown"
            raise RuntimeError(f"handInit 失败: {err_msg}")

        if not _lib.handIsOperational(self._handle):
            err = _lib.handGetError(self._handle)
            err_msg = err.decode() if err else "unknown"
            raise RuntimeError(f"手未就绪: {err_msg}")

        slave_count = _lib.handGetSlaveCount(self._handle)
        print(f"  EC Hand 已连接: ifname={self.ifname}, "
              f"slave_id={self.slave_id}, slaves={slave_count}")

    def disconnect(self):
        """安全关闭连接"""
        self.stop_loop()
        if self._handle is not None:
            _lib.handClose(self._handle)
            self._handle = None

    @property
    def is_connected(self) -> bool:
        return self._handle is not None

    # ═══════════════════════════════════════════════════════════
    # 后台控制循环 (PDO 模式设置, 不依赖 SDO)
    # ═══════════════════════════════════════════════════════════

    def _control_loop(self):
        """1ms 控制循环 — handSetMode (PDO) + handProcess"""
        while self._running:
            if self._handle is not None:
                with self._lock:
                    # 每周期通过 PDO 设置模式
                    _lib.handSetMode(self._handle, self._current_mode)
                    self._wkc = _lib.handProcess(self._handle)
            time.sleep(0.001)

    def start_loop(self, mode: int = HAND_MODE_POSITION):
        """启动后台控制循环"""
        if self._running:
            return
        self._current_mode = mode

        # 尝试 SDO 初始化 (best-effort, 某些固件不支持 0x6131)
        ret = _lib.handInitMode(self._handle, mode)
        if ret != HAND_OK:
            err = _lib.handGetError(self._handle)
            print(f"  ⚠ SDO handInitMode 不可用, 将使用 PDO 设置模式")
        else:
            print(f"  ✓ SDO 模式初始化成功")

        self._running = True
        self._thread = threading.Thread(target=self._control_loop, daemon=True)
        self._thread.start()
        time.sleep(0.15)
        print(f"  控制循环已启动 (mode={mode}, 1ms PDO)")

    def stop_loop(self):
        """停止后台控制循环"""
        self._running = False
        if self._thread is not None and self._thread.is_alive():
            self._thread.join(timeout=0.5)
            self._thread = None

    # ═══════════════════════════════════════════════════════════
    # 模式控制
    # ═══════════════════════════════════════════════════════════

    def set_mode(self, mode: int):
        """切换控制模式 — 下次 PDO 周期生效"""
        self._current_mode = mode

    def init_mode(self, mode: int):
        """SDO 初始化模式 (best-effort)"""
        self._current_mode = mode
        if self._handle is not None:
            with self._lock:
                _lib.handInitMode(self._handle, mode)

    def set_impedance(self, level: int):
        """设置阻抗等级 (1=软, 2=中, 3=硬) — SDO 0x6201"""
        self._impedance_level = level
        if self._handle is not None:
            with self._lock:
                ret = _lib.setImpedanceMode(self._handle, level)
                if ret != HAND_OK:
                    print(f"  ⚠ 阻抗SDO写入失败 (level={level}), "
                          f"使用固件默认参数 — 可能偏硬")
                else:
                    print(f"  ✓ 阻抗已设为 {level} "
                          f"({'SOFT' if level==1 else 'MEDIUM' if level==2 else 'HARD'})")

    @property
    def wkc(self) -> int:
        """最近一次通信 WKC"""
        return self._wkc

    # ═══════════════════════════════════════════════════════════
    # 控制命令
    # ═══════════════════════════════════════════════════════════

    def set_positions(self, pos_deg: List[float]):
        """设置 6 关节目标角度 (度)"""
        if self._handle is None or len(pos_deg) < 6:
            return
        arr = (c_float * 6)(*[float(v) for v in pos_deg[:6]])
        with self._lock:
            ret = _lib.handSetPositions(self._handle, cast(arr, POINTER(c_float)))
        return ret

    def set_forces(self, force_nm: List[float]):
        """设置 5 指目标力矩 (N·m, 0=不控制, 范围 0.12~0.5)"""
        if self._handle is None or len(force_nm) < 5:
            return
        arr = (c_float * 5)(*[float(v) for v in force_nm[:5]])
        with self._lock:
            ret = _lib.handSetForces(self._handle, cast(arr, POINTER(c_float)))
        return ret

    # ═══════════════════════════════════════════════════════════
    # 传感器读取 — 返回 Python List[float]
    # ═══════════════════════════════════════════════════════════

    def get_positions(self) -> Optional[List[float]]:
        """读取实际关节角度 [6] (度)"""
        if self._handle is None:
            return None
        arr = (c_float * 6)()
        with self._lock:
            ret = _lib.handGetPositions(self._handle, arr)
        return list(arr) if ret == HAND_OK else None

    def get_velocities(self) -> Optional[List[float]]:
        """读取实际关节速度 [6] (度/秒)"""
        if self._handle is None:
            return None
        arr = (c_float * 6)()
        with self._lock:
            ret = _lib.handGetVelocities(self._handle, arr)
        return list(arr) if ret == HAND_OK else None

    def get_forces(self) -> Optional[List[float]]:
        """读取实际接触力 [5] (N) — 拇指+四指"""
        if self._handle is None:
            return None
        arr = (c_float * 5)()
        with self._lock:
            ret = _lib.handGetForces(self._handle, arr)
        return list(arr) if ret == HAND_OK else None

    def get_currents(self) -> Optional[List[float]]:
        """读取电机电流 [5] (A)"""
        if self._handle is None:
            return None
        arr = (c_float * 5)()
        with self._lock:
            ret = _lib.handGetCurrents(self._handle, arr)
        return list(arr) if ret == HAND_OK else None

    # ═══════════════════════════════════════════════════════════
    # 批量读取
    # ═══════════════════════════════════════════════════════════

    def read_all(self) -> Dict[str, Any]:
        """一次性读取所有传感器数据"""
        forces = self.get_forces()
        return {
            "actual_pos": self.get_positions(),
            "velocity": self.get_velocities(),
            "force": forces,
            "current": self.get_currents(),
            "wkc": self._wkc,
            "impedance_level": self._impedance_level,
            "control_mode": self._current_mode,
            "max_force": max(forces) if forces else None,
        }

    def __repr__(self) -> str:
        conn = "connected" if self.is_connected else "disconnected"
        return (f"ECHand(ifname={self.ifname}, slave={self.slave_id}, "
                f"{conn}, mode={self._current_mode})")
