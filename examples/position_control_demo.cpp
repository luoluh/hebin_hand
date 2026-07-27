/**
 * 键盘控制阻抗位置示例
 * 按 A/B/C 键切换到预设位置，按 Q 退出
 */

#include "hand_controller.h"
#include <stdio.h>
#include <unistd.h>
#include <termios.h>
#include <signal.h>
#include <ctype.h>

volatile int running = 1;

void signal_handler(int sig) {
    running = 0;
}

// 设置终端为非阻塞模式
void set_nonblocking_input() {
    struct termios tty;
    tcgetattr(STDIN_FILENO, &tty);
    tty.c_lflag &= ~(ICANON | ECHO);  // 关闭行缓冲和回显
    tty.c_cc[VMIN] = 0;   // 非阻塞读取
    tty.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSANOW, &tty);
}

// 恢复终端设置
void restore_terminal() {
    struct termios tty;
    tcgetattr(STDIN_FILENO, &tty);
    tty.c_lflag |= (ICANON | ECHO);
    tcsetattr(STDIN_FILENO, TCSANOW, &tty);
}

int main(int argc, char *argv[])
{
    printf("=== 灵巧手键盘控制示例 ===\n\n");
    
    const char* ifname = (argc > 1) ? argv[1] : "eth0";
    printf("使用网卡: %s\n\n", ifname);
    
    // 初始化
    HandController hand = handInit(ifname, 1);
    if (hand == NULL) {
        printf("初始化失败！\n");
        return -1;
    }
    
    if (!handIsOperational(hand)) {
        printf("设备未就绪\n");
        handClose(hand);
        return -1;
    }
    
    signal(SIGINT, signal_handler);
    

    
    printf("========== 键盘控制 ==========\n");
    handInitMode(hand, HAND_MODE_POSITION);
    
    // 预设位置
    float position_A[6] = {10.0, 10.0, 10.0, 10.0, 10.0, 10.0};
    float position_B[6] = {22.0, 45.0, 10.0, 10.0, 10.0, 43.0};
    float position_C[6] = {5.0, 70.0, 70.0, 70.0, 70.0, 53.0};
    
    float target_positions[6] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    float current_positions[6];
    
    printf("\n控制说明:\n");
    printf("  A - 移动到位置 A (五指伸展)\n");
    printf("  B - 移动到位置 B (手势 OK)\n");
    printf("  C - 移动到位置 C (手势 握拳)\n");
    printf("  Q - 退出程序\n");
    printf("\n开始运行，请按键控制...\n\n");
    
    set_nonblocking_input();
    
    int count = 0;
    
    while (running) {
        // 读取键盘输入
        char key;
        if (read(STDIN_FILENO, &key, 1) > 0) {
            key = toupper(key);
            
            if (key == 'A') {
                printf("\n>>> 切换到位置 A (五指伸展) \n");
                for (int i = 0; i < 6; i++) target_positions[i] = position_A[i];
            }
            else if (key == 'B') {
                printf("\n>>> 切换到位置 B (手势 OK) \n");
                for (int i = 0; i < 6; i++) target_positions[i] = position_B[i];
            }
            else if (key == 'C') {
                printf("\n>>> 切换到位置 C (手势 握拳))\n");
                for (int i = 0; i < 6; i++) target_positions[i] = position_C[i];
            }
            else if (key == 'Q') {
                printf("\n退出程序...\n");
                running = 0;
                break;
            }
        }
        
        // 完全按照 impedance_demo 的方式
        handSetMode(hand, HAND_MODE_POSITION);
        handSetPositions(hand, target_positions);
        handProcess(hand);
        handGetPositions(hand, current_positions);
        
        if (count % 10 == 0) {
            printf("当前位置: ");
            for (int i = 0; i < 6; i++) {
                printf("%.2f ", current_positions[i]);
            }
            printf("度\r");
            fflush(stdout);
        }
        
        count++;
        usleep(1000);
    }
    
    printf("\n\n正在关闭...\n");
    restore_terminal();
    handClose(hand);
    printf("程序结束\n");
    
    return 0;
}
