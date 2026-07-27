#!/bin/bash

# 清理编译文件

echo "清理编译文件..."

if [ -d "build" ]; then
    rm -rf build
    echo "已删除 build/ 目录"
else
    echo "build/ 目录不存在"
fi

echo "清理完成"
