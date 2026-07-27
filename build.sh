#!/bin/bash

# 灵巧手SDK编译脚本

echo "=== 灵巧手SDK编译脚本 ==="
echo ""

# 检查是否在正确的目录
if [ ! -f "CMakeLists.txt" ]; then
    echo "错误: 请在handcontrol_ethercatdemo目录下运行此脚本"
    exit 1
fi

# 创建build目录
echo "创建build目录..."
mkdir -p build
cd build

# 运行CMake
echo "运行CMake配置..."
cmake ..
if [ $? -ne 0 ]; then
    echo "错误: CMake配置失败"
    exit 1
fi

# 编译
echo ""
echo "开始编译..."
make -j$(nproc)
if [ $? -ne 0 ]; then
    echo "错误: 编译失败"
    exit 1
fi

echo ""
echo "=== 编译成功！ ==="
echo ""
echo "可执行文件位于 build/ 目录："
ls -lh | grep -E "^-.*x.*demo"
echo ""
echo "运行示例（需要root权限）："
echo "  sudo ./basic_control_demo eth0"
echo ""
echo "将 eth0 替换为你的实际网卡名称"
