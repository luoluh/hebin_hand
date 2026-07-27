# 快速开始指南

## 5分钟快速上手

### 1. 检查系统要求

- Linux 操作系统（Ubuntu 20.04 / 22.04 LTS 推荐）
- 已安装 CMake 3.16+ 和 GCC 9.0+
- 千兆以太网口 (RJ45)
- 有 root 权限

### 2. 查找网卡名称

连接灵巧手后，确定使用的网卡名称：

```bash
ifconfig
# 或
ip addr
```

常见网卡名：`eth0`、`enp4s0`、`eno1`、`enp0s31f6` 等。

### 3. 编译

```bash
cd handcontrol_ec_demo_v2.2

# 方式一：脚本
chmod +x build.sh && ./build.sh

# 方式二：手动
mkdir -p build && cd build
cmake ..
make -j$(nproc)
```

编译成功后在 `build/` 目录生成可执行文件。

### 4. 运行第一个示例

**重要：必须使用 sudo 运行！**

```bash
sudo ./build/position_control_demo eth0
```

将 `eth0` 替换为实际网卡名。启动后按 A/B/C 切换预设手型，按 Q 退出。

### 5. 示例程序说明

| 程序 | 功能 | 运行方式 |
|------|------|---------|
| `position_control_demo` | 键盘控制位置：A/B/C 切换预设手型，Q 退出 | `sudo ./build/position_control_demo eth0` |
| `Admittance_ceshi_demo` | 阻抗模式轨迹：启动时选 软/中/硬 阻抗等级 | `sudo ./build/Admittance_ceshi_demo eth0` |
| `Admittance_force` | 阻抗切力控：三次多项式轨迹 → 力控5秒 → 返回 | `sudo ./build/Admittance_force eth0` |
| `guihuapos` | 轨迹规划回放：启动时选 A=快速 / B=慢速 | `sudo ./build/guihuapos eth0` |

### 6. 第一个自己的程序

```cpp
#include "hand_controller.h"
#include <unistd.h>
#include <signal.h>

volatile int running = 1;
void sig_handler(int s) { running = 0; }

int main(int argc, char* argv[]) {
    const char* ifname = (argc > 1) ? argv[1] : "eth0";
    signal(SIGINT, sig_handler);

    // 1. 初始化
    HandController hand = handInit(ifname, 1);
    if (!hand || !handIsOperational(hand)) {
        printf("初始化失败: %s\n", handGetError(hand));
        return -1;
    }

    // 2. 设模式
    handInitMode(hand, HAND_MODE_POSITION);

    // 3. 控制循环
    float target[6] = {25, 20, 80, 80, 80, 45};
    float actual[6];

    while (running) {
        handSetMode(hand, HAND_MODE_POSITION);
        handSetPositions(hand, target);
        int wkc = handProcess(hand);
        handGetPositions(hand, actual);

        printf("pos: %.1f %.1f %.1f %.1f %.1f %.1f | wkc=%d\n",
               actual[0],actual[1],actual[2],actual[3],actual[4],actual[5], wkc);
        usleep(1000);  // 1ms
    }

    // 4. 清理
    handClose(hand);
    return 0;
}
```

编译并运行：
```bash
g++ -I../include -L../lib -L../soem_deps/lib -o my_demo my_demo.cpp \
    -lhand_controller -lsoem -lpthread -lrt \
    -Wl,-rpath,../lib:../soem_deps/lib

sudo ./my_demo eth0
```

### 7. 常用控制模式

| 场景 | 模式常量 | 关键 API |
|------|---------|---------|
| 位置控制 | `HAND_MODE_POSITION` (409) | `handSetPositions()` |
| 力控制 | `HAND_MODE_FORCE` (402) | `handSetForces()` — 注意只有5指，范围 0.12~0.5 N·m |
| 阻抗控制 | `HAND_MODE_IMPEDANCE` (403) | `setImpedanceMode()` + `handSetPositions()` |
| 轨迹规划 | `HAND_MODE_PLANNERPOS` (405) | `handSetPositions()` + 上位机轨迹生成 |

### 8. 常见问题

**Q: 提示 "Operation not permitted"**
A: 必须用 `sudo` 运行。EtherCAT 需要 root 权限访问原始套接字。

**Q: 提示 "No slaves found" 或 handInit() 返回 NULL**
A: 检查：① 网卡名是否正确（`ifconfig` 确认）；② 灵巧手是否已上电；③ 网线是否插好；④ `sudo ip link set eth0 up` 启用以太网口。

**Q: 编译错误 "hand_controller.h: No such file"**
A: 确认 include 路径正确（`-I../include`），或检查 `soem_deps/` 目录完整。

**Q: 手指不动**
A: 确认：① 已调用 `handInitMode()` 设置模式；② 循环中调用了 `handProcess()`；③ 目标值在有效范围内（位置：0~60°/75°，力：0.12~0.5 N·m）。

**Q: WKC 值异常（小于预期值2）**
A: 可能原因：网线松动、电磁干扰、CPU 负载过高。`handIsOperational()` 不会检测到运行中掉线——通过 WKC 判断才是实时诊断。

**Q: 编译报错 "undefined reference to hand..."**
A: 确认链接了所有库：`-lhand_controller -lsoem -lpthread -lrt`，且 `rpath` 正确指向 `lib/` 和 `soem_deps/lib/`。

### 9. 下一步

- 阅读 [README.md](README.md) 了解完整 API
- 查看 [examples/](examples/) 目录中的示例代码
- 阅读 `灵巧手SDK_API手册_V2.3.0.docx` 获取详细 API 参考

## 安全提示

⚠️ 首次使用前：
1. 确保灵巧手周围无障碍物
2. 从小幅度/小力矩开始测试
3. 随时准备按 **Ctrl+C** 停止程序
4. 出现异常立即断电

## 技术支持

遇到问题？请联系技术支持团队。
