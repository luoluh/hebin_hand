# 灵巧手 EtherCAT 控制 SDK

## 简介

本SDK提供了灵巧手 EtherCAT 通信和控制的完整功能，包括位置控制、力控制、阻抗控制、轨迹规划等多种控制模式。当前版本采用 SM（Sync Manager）同步模式，通信周期可达 1ms。

版本: **V2.3.0** | 发布日期: 2026-07 | 平台: Linux x86_64

## 目录结构

```
handcontrol_ec_demo_v2.2/
├── include/                  # 头文件
│   └── hand_controller.h     # HandController API 入口
├── src/                      # 源码
│   └── hand_controller.cpp   # SDk 实现（SOEM + SM模式）
├── lib/                      # 预编译动态库
│   ├── libhand_controller.so
│   ├── libhand_controller.so.1
│   └── libhand_controller.so.1.0.0
├── soem_deps/                # SOEM EtherCAT 主站协议栈
│   ├── include/
│   └── lib/
├── examples/                 # 示例程序
│   ├── position_control_demo.cpp   # 键盘控制位置示例
│   ├── Admittance_ceshi_demo.cpp   # 阻抗模式轨迹示例
│   ├── Admittance_force.cpp        # 阻抗切力控示例
│   └── guihuapos.cpp               # 轨迹规划回放示例
├── CMakeLists.txt            # CMake 构建文件
├── build.sh                  # 一键编译脚本
├── clean.sh                  # 清理脚本
├── VERSION                   # 版本号
└── README.md
```

## 系统要求

| 类别 | 要求 |
|------|------|
| 操作系统 | Ubuntu 20.04 / 22.04 LTS |
| 编译器 | GCC 9.0+、CMake 3.16+ |
| 硬件 | x86_64、千兆以太网口 (RJ45) |
| 权限 | root 或 CAP_NET_RAW |
| 网卡（SM模式） | 通用千兆网卡即可（Realtek/Broadcom 等） |
| 网卡（DC模式） | Intel I210/I219/I225 系列（硬件支持，SDK未封装） |

## 编译

```bash
# 方式一：使用编译脚本
chmod +x build.sh
./build.sh

# 方式二：手动编译
mkdir -p build && cd build
cmake ..
make -j$(nproc)
```

编译成功后，可执行文件生成在 `build/` 目录中。

## 运行示例

**重要：需要 root 权限！**

```bash
# 位置控制示例（键盘交互）
sudo ./build/position_control_demo eth0

# 阻抗模式轨迹示例
sudo ./build/Admittance_ceshi_demo eth0

# 阻抗切力控示例（位置轨迹 → 力控 → 返回）
sudo ./build/Admittance_force eth0

# 轨迹规划回放示例
sudo ./build/guihuapos eth0
```

## API 核心概念

### 句柄类型
```cpp
HandController hand = handInit("eth0", 1);  // 不透明句柄，非指针
```

### 控制模式

| 宏 | 值 | 说明 |
|----|----|------|
| `HAND_MODE_POSITION` | 409 | PID 位置控制 |
| `HAND_MODE_FORCE` | 402 | PD 力控制 |
| `HAND_MODE_IMPEDANCE` | 403 | PD 阻抗控制 |
| `HAND_MODE_PLANNERPOS` | 405 | 规划器位置模式 |

### 阻抗等级

| 宏 | 值 | 特性 |
|----|----|------|
| `IMPEDANCE_SOFT` | 1 | 软：柔顺度高 |
| `IMPEDANCE_MEDIUM` | 2 | 中：平衡 |
| `IMPEDANCE_HARD` | 3 | 硬：刚性强 |

## API 快速参考

### 初始化与关闭
```cpp
#include "hand_controller.h"

HandController hand = handInit("eth0", 1);   // 初始化
if (!hand || !handIsOperational(hand)) {
    printf("初始化失败: %s\n", handGetError(hand));
    return -1;
}
// ... 使用 ...
handClose(hand);                              // 关闭
```

### 位置控制
```cpp
float positions[6] = {30.0f, 40.0f, 40.0f, 40.0f, 40.0f, 30.0f};

// 首次设模式用 SDO 确保可靠
handInitMode(hand, HAND_MODE_POSITION);

while (running) {
    handSetMode(hand, HAND_MODE_POSITION);    // 循环中用 PDO 快速切换
    handSetPositions(hand, positions);         // 设目标角度（度）
    handProcess(hand);                         // 收发数据
    usleep(1000);                              // 1ms 周期
}
```

关节运动范围：[0]拇指弯曲 0~60°, [1-4]食指~小指 0~75°, [5]拇指侧摆 0~60°

### 力控制
```cpp
float forces[5] = {0.3f, 0.35f, 0.35f, 0.0f, 0.0f};  // 0 = 不控制

handInitMode(hand, HAND_MODE_FORCE);

while (running) {
    handSetMode(hand, HAND_MODE_FORCE);
    handSetForces(hand, forces);              // 设目标力矩（N·m）
    handProcess(hand);
    usleep(1000);
}
```

力矩范围：0.12 ~ 0.5 N·m。只有5个手指参与力控（不含拇指侧摆关节）。

### 阻抗控制
```cpp
handInitMode(hand, HAND_MODE_IMPEDANCE);
setImpedanceMode(hand, IMPEDANCE_MEDIUM);     // 1=软 2=中 3=硬

while (running) {
    handSetMode(hand, HAND_MODE_IMPEDANCE);
    handSetPositions(hand, positions);
    handProcess(hand);
    usleep(1000);
}
```

### 读取反馈
```cpp
float pos[6], vel[6], force[5], curr[5];

handProcess(hand);                            // 先收发数据
handGetPositions(hand, pos);                  // 实际角度（度）
handGetVelocities(hand, vel);                 // 实际速度（度/秒）
handGetForces(hand, force);                   // 实际力（N）
handGetCurrents(hand, curr);                  // 实际电流（A）
```

### 系统维护
```cpp
float min[6], max[6];
getHandSoftLimitRange(hand, min, max);        // 查询软限位
setZeroCalibration(hand);                     // 零位标定（手指会运动！）
clearHandError(hand);                         // 清除错误
```

## API 函数速查

| 函数 | 说明 |
|------|------|
| `handInit(ifname, slaveId)` | 初始化 EtherCAT 主站（SM模式） |
| `handClose(ctrl)` | 关闭通信，释放资源 |
| `handIsOperational(ctrl)` | 检查初始化是否成功（注意：非实时诊断） |
| `handGetSlaveCount(ctrl)` | 查询检测到的从站数 |
| `handGetError(ctrl)` | 获取最近错误描述 |
| `handSetMode(ctrl, mode)` | 快速设置控制模式（PDO） |
| `handInitMode(ctrl, mode)` | 可靠初始化控制模式（SDO） |
| `handGetMode(ctrl, &mode)` | 读取当前控制模式 |
| `handSetPositions(ctrl, pos[6])` | 设置6指目标角度（度） |
| `handGetPositions(ctrl, pos[6])` | 读取6指实际角度（度） |
| `handSetForces(ctrl, force[5])` | 设置5指目标力矩（N·m） |
| `handGetForces(ctrl, force[5])` | 读取5指实际力（N） |
| `handGetVelocities(ctrl, vel[6])` | 读取6指速度（度/秒） |
| `handGetCurrents(ctrl, curr[5])` | 读取5指电流（A） |
| `setImpedanceMode(ctrl, level)` | 设置阻抗等级（1/2/3） |
| `getImpedanceMode(ctrl, &level)` | 读取当前阻抗等级 |
| `handProcess(ctrl)` | EtherCAT 收发处理（必须周期调用） |
| `getHandSoftLimitRange(ctrl, min, max)` | 查询软限位范围 |
| `setZeroCalibration(ctrl)` | 执行零位标定 |
| `clearHandError(ctrl)` | 清除错误状态 |

## 通信诊断

实时通信状态应通过 `handProcess()` 的返回值（WKC）判断：

```cpp
int wkc = handProcess(hand);
if (wkc < 2) {
    // 通信异常：检查网线、从站状态、CPU负载
    // 注意：handIsOperational() 不会检测到运行中掉线
}
```

## 同步模式说明

当前 SDK 使用 **SM（Sync Manager）** 同步模式（`ec_slave[].hasdc = FALSE`），通过 SM 事件寄存器触发 PDO 数据交换。通用千兆网卡即可稳定运行 1ms 周期。

灵巧手硬件同时支持 **DC（Distributed Clock）** 模式，但 SDK 未封装。DC 依赖 IEEE 1588 硬件时间戳，需 Intel 千兆网卡（I210/I219/I225）。如需 DC 支持请联系技术支持。

## 注意事项

1. **权限**：EtherCAT 需要 root 权限或 CAP_NET_RAW 能力
2. **网卡名称**：初始化需指定正确网卡名（`ifconfig` 或 `ip addr` 查看）
3. **模式切换**：首次切换建议用 `handInitMode()`（SDO），循环中用 `handSetMode()`（PDO）
4. **handIsOperational()**：仅反映初始化结果，不是实时硬件诊断。运行中掉线不会被检测到
5. **WKC 诊断**：实时通信状态通过 `handProcess()` 的返回值判断
6. **力控制**：力矩范围 0.12~0.5 N·m，设为 0 表示不控制该手指
7. **位置范围**：拇指弯曲/侧摆 0~60°，四指 0~75°
8. **安全**：首次使用确保灵巧手周围无障碍物，从小力矩/小位移开始测试
9. **标定**：调用 `setZeroCalibration()` 时手指会自动运动

## 技术支持

如有问题，请联系技术支持团队。
