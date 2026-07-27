/**
 * @file guihuapos.cpp
 * @brief 6手指位置轨迹回放 - 内置轨迹生成，启动时键盘选择快慢
 *
 * 波形: 正弦上升 -> 极值停顿 -> 正弦下降 -> 极值停顿 -> 循环
 *
 * 用法: sudo ./guihuapos <ifname>
 *
 * 启动后按 A/B 选择快慢:
 *   A = 快速 (0.8 Hz)
 *   B = 慢速 (0.3 Hz)
 */

#include "hand_controller.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include <math.h>
#include <vector>

extern "C" {
#include "soem/ethercat.h"
}

// ============================================
// 可调参数
// ============================================
#define CYCLE_US          1000    // 控制周期(微秒), 越小步进越密
#define FREQ_FAST         0.8f    // A: 快速摆动频率
#define FREQ_SLOW         0.3f    // B: 慢速摆动频率
#define HOLD_TIME_S       1.0f    // 极值停顿时间(秒)
#define DURATION_S        10.0f   // 总时长(秒) - 轨迹生成用

#define PRINT_INTERVAL_MS 500
#define SDO_READ_INTERVAL_NS 2000000000LL

#define SDO_ERR_INDEX     0x603F
#define SDO_STATUS_INDEX  0x6041
#define SDO_PROTECT_INDEX 0x6205

#define FINGER_COUNT 6

static volatile int g_running = 1;

static void signal_handler(int sig) {
    (void)sig;
    g_running = 0;
}

static int64_t get_time_us() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

static int64_t get_time_ns() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
}

// ============================================
// 内置轨迹生成 (正弦 + 极值停顿)
// ============================================
static void generate_trajectory(std::vector<std::vector<float>>& traj, float freq_hz) {
    traj.clear();

    printf("轨迹参数: %.1fHz, 周期%.1fs, 停顿%.0fs\n",
           (double)freq_hz, 1.0 / freq_hz, (double)HOLD_TIME_S);

    const float center[FINGER_COUNT] = {
        25.0f,   // [0] 大拇指弯曲
        38.0f,   // [1] 食指
        38.0f,   // [2] 中指
        38.0f,   // [3] 无名指
        38.0f,   // [4] 小指
        25.0f,   // [5] 大拇指侧摆
    };
    const float amplitude[FINGER_COUNT] = {
        20.0f,   // [0]
        30.0f,   // [1]
        30.0f,   // [2]
        30.0f,   // [3]
        30.0f,   // [4]
        20.0f,   // [5]
    };
    const float phase_offset[FINGER_COUNT] = {
        (float)M_PI, 0.0f, 0.0f, 0.0f, 0.0f, (float)M_PI
    };

    float max_pos[FINGER_COUNT], min_pos[FINGER_COUNT];
    for (int f = 0; f < FINGER_COUNT; f++) {
        max_pos[f] = center[f] + amplitude[f];
        min_pos[f] = center[f] - amplitude[f];
    }

    int hold_steps      = (int)(HOLD_TIME_S * 1000000 / CYCLE_US);
    int half_sine_steps = (int)(0.5f / freq_hz * 1000000.0f / CYCLE_US);
    int cycle_steps     = 2 * half_sine_steps + 2 * hold_steps;
    int num_cycles      = (int)(DURATION_S * freq_hz);
    if (num_cycles < 1) num_cycles = 1;

    printf("总%.0fs, %d步\n",
           (double)cycle_steps * num_cycles * CYCLE_US / 1000000.0,
           cycle_steps * num_cycles);

    for (int c = 0; c < num_cycles; c++) {
        for (int i = 0; i < half_sine_steps; i++) {
            float phase = (float)i / half_sine_steps;
            std::vector<float> pos(FINGER_COUNT);
            for (int f = 0; f < FINGER_COUNT; f++) {
                pos[f] = center[f] + amplitude[f]
                       * sinf(-(float)M_PI_2 + phase * (float)M_PI + phase_offset[f]);
            }
            traj.push_back(pos);
        }
        for (int i = 0; i < hold_steps; i++) {
            std::vector<float> pos(FINGER_COUNT);
            for (int f = 0; f < FINGER_COUNT; f++) {
                pos[f] = (phase_offset[f] != 0.0f) ? min_pos[f] : max_pos[f];
            }
            traj.push_back(pos);
        }
        for (int i = 0; i < half_sine_steps; i++) {
            float phase = (float)i / half_sine_steps;
            std::vector<float> pos(FINGER_COUNT);
            for (int f = 0; f < FINGER_COUNT; f++) {
                pos[f] = center[f] + amplitude[f]
                       * sinf((float)M_PI_2 + phase * (float)M_PI + phase_offset[f]);
            }
            traj.push_back(pos);
        }
        for (int i = 0; i < hold_steps; i++) {
            std::vector<float> pos(FINGER_COUNT);
            for (int f = 0; f < FINGER_COUNT; f++) {
                pos[f] = (phase_offset[f] != 0.0f) ? max_pos[f] : min_pos[f];
            }
            traj.push_back(pos);
        }
    }
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        printf("Usage: sudo %s <ifname>\n", argv[0]);
        printf("\n启动后选择 A/B 调节手指快慢\n");
        return 1;
    }

    const char* ifname = argv[1];

    // ---- 频率选择 ----
    printf("\n========== 选择手指快慢 ==========\n");
    printf("A - 快速 (%.1f Hz)\n", (double)FREQ_FAST);
    printf("B - 慢速 (%.1f Hz)\n", (double)FREQ_SLOW);
    printf("Choice (A/B): ");
    fflush(stdout);

    float freq_hz = FREQ_FAST;  // 默认快速
    int c = getchar();
    while (getchar() != '\n');
    if (c == 'A' || c == 'a') {
        freq_hz = FREQ_FAST;
        printf(">> 快速模式, %.1f Hz\n", (double)freq_hz);
    } else if (c == 'B' || c == 'b') {
        freq_hz = FREQ_SLOW;
        printf(">> 慢速模式, %.1f Hz\n", (double)freq_hz);
    } else {
        printf(">> 无效输入, 使用默认快速 %.1f Hz\n", (double)freq_hz);
    }

    // ---- 生成轨迹 ----
    printf("生成轨迹...\n");
    std::vector<std::vector<float>> traj;
    generate_trajectory(traj, freq_hz);
    size_t step_count = traj.size();
    printf("完成: %zu 步, 约 %.1f 秒\n", step_count,
           (double)step_count * CYCLE_US / 1000000.0);

    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    HandController hand = handInit(ifname, 1);
    if (hand == NULL) {
        printf("初始化失败\n");
        return -1;
    }

    if (!handIsOperational(hand)) {
        printf("设备未就绪\n");
        handClose(hand);
        return -1;
    }

    handInitMode(hand, HAND_MODE_POSITION);

    printf("\n开始轨迹回放... (Ctrl+C 退出)\n\n");

    size_t step = 0;
    int64_t loop_count = 0;
    int64_t next_cycle = get_time_us();
    int64_t next_print = get_time_ns() + PRINT_INTERVAL_MS * 1000000L;
    int64_t next_sdo = 0;
    int wkc_fail = 0, wkc_consec = 0, wkc_max_consec = 0;
    int was_failing = 0;

    while (g_running) {
        handSetMode(hand, HAND_MODE_POSITION);
        handSetPositions(hand, traj[step].data());
        int wkc = handProcess(hand);

        step++;
        if (step >= step_count) {
            step = 0;
        }
        loop_count++;

        if (wkc < 2) {
            wkc_fail++;
            wkc_consec++;
            if (wkc_consec > wkc_max_consec) wkc_max_consec = wkc_consec;
            if (!was_failing) {
                printf("\n[DROP] wkc=%d\n", wkc);
            }
            was_failing = 1;
        } else {
            if (was_failing) {
                printf("[RECV] recovered after %d drops\n", wkc_consec);
            }
            wkc_consec = 0;
            was_failing = 0;
        }

        int64_t now = get_time_ns();
        if (now >= next_print) {
            float current_positions[6];
            handGetPositions(hand, current_positions);
            printf("[%5.1fs] loop=%lld wkc=%d fail=%d ",
                   loop_count * CYCLE_US / 1000000.0,
                   (long long)loop_count, wkc, wkc_fail);
            printf("pos:");
            for (int i = 0; i < 6; i++) {
                printf(" %.1f", current_positions[i]);
            }
            printf("\n");
            next_print = now + PRINT_INTERVAL_MS * 1000000L;

            if (now >= next_sdo) {
                uint16_t err_code = 0, status_word = 0, protect = 0;
                int sz;
                sz = (int)sizeof(err_code);
                ec_SDOread(1, SDO_ERR_INDEX, 0x00, FALSE, &sz, &err_code, EC_TIMEOUTRXM);
                sz = (int)sizeof(status_word);
                ec_SDOread(1, SDO_STATUS_INDEX, 0x00, FALSE, &sz, &status_word, EC_TIMEOUTRXM);
                sz = (int)sizeof(protect);
                ec_SDOread(1, SDO_PROTECT_INDEX, 0x00, FALSE, &sz, &protect, EC_TIMEOUTRXM);
                printf("[SDO] err=0x%04X status=%u protect=%u\n", err_code, status_word, protect);
                next_sdo = now + SDO_READ_INTERVAL_NS;
            }
        }

        next_cycle += CYCLE_US;
        int64_t now_us = get_time_us();
        int64_t delta = next_cycle - now_us;
        if (delta > 0) {
            usleep((useconds_t)delta);
        }
    }

    printf("\n正在关闭...\n");
    handClose(hand);
    printf("程序结束  loop=%lld wkc_fail=%d max_consec=%d\n",
           (long long)loop_count, wkc_fail, wkc_max_consec);
    return 0;
}
