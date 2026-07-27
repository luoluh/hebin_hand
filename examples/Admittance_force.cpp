#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <math.h>
#include <vector>
#include "hand_controller.h"

#define CYCLE_US 1000
#define MOVE_TIME_S 0.8f
#define PAUSE_TIME_S 3.0f
#define FORCE_TIME_S 5.0f

volatile int running = 1;

void signal_handler(int sig) {
    (void)sig;
    running = 0;
}

// 三次多项式轨迹: θ(t) = a0 + a1*t + a2*t² + a3*t³
// 边界条件: θ(0)=start, θ(T)=target, θ̇(0)=0, θ̇(T)=0
// → a0=start, a1=0, a2=3(target-start)/T², a3=-2(target-start)/T³
static void generate_trajectory(std::vector<std::vector<float>>& traj,
                                 const float* start_pos,
                                 const float* target_pos) {
    traj.clear();

    int move_steps  = (int)(MOVE_TIME_S * 1000000 / CYCLE_US);
    int pause_steps = (int)(PAUSE_TIME_S * 1000000 / CYCLE_US);
    float T = MOVE_TIME_S;

    // 阶段1: 三次多项式 — 从起点到目标 (start → target)
    for (int i = 0; i < move_steps; i++) {
        float t = (float)i / move_steps * T;
        float t2 = t * t;
        float t3 = t2 * t;
        std::vector<float> pos(6);
        for (int f = 0; f < 6; f++) {
            float a0 = start_pos[f];
            float a2 = 3.0f * (target_pos[f] - start_pos[f]) / (T * T);
            float a3 = -2.0f * (target_pos[f] - start_pos[f]) / (T * T * T);
            pos[f] = a0 + a2 * t2 + a3 * t3;
        }
        traj.push_back(pos);
    }

    // 阶段2: 在目标位置保持
    for (int i = 0; i < pause_steps; i++)
        traj.push_back(std::vector<float>(target_pos, target_pos + 6));
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        printf("Usage: sudo %s <ifname>\n", argv[0]);
        return 1;
    }

    printf("\n========== Select Impedance Mode ==========\n");
    printf("A - Soft\n");
    printf("B - Medium\n");
    printf("C - Hard\n");
    printf("Choice (A/B/C): ");
    fflush(stdout);

    int impedance = IMPEDANCE_MEDIUM;
    int c = getchar();
    while (getchar() != '\n');
    if (c == 'A' || c == 'a') {
        impedance = IMPEDANCE_SOFT;
        printf(">> Soft mode selected\n");
    } else if (c == 'B' || c == 'b') {
        impedance = IMPEDANCE_MEDIUM;
        printf(">> Medium mode selected\n");
    } else if (c == 'C' || c == 'c') {
        impedance = IMPEDANCE_HARD;
        printf(">> Hard mode selected\n");
    } else {
        printf(">> Invalid, using Medium (default)\n");
    }

    signal(SIGINT, signal_handler);

    printf("\nInitializing hand...\n");
    HandController hand = handInit(argv[1], 1);
    if (!hand) {
        printf("Init failed\n");
        return -1;
    }
    if (!handIsOperational(hand)) {
        printf("Not operational\n");
        handClose(hand);
        return -1;
    }
    printf("Ready. Slaves: %d\n", handGetSlaveCount(hand));

    setImpedanceMode(hand, impedance);
    handInitMode(hand, HAND_MODE_IMPEDANCE);

    // 读取当前关节角度作为起点
    float start_pos[6];
    handGetPositions(hand, start_pos);
    printf("\nCurrent positions: %.1f %.1f %.1f %.1f %.1f %.1f deg\n",
           start_pos[0], start_pos[1], start_pos[2], start_pos[3], start_pos[4], start_pos[5]);

    // 定义期望目标关节角度
    float target_pos[6] = {15.0f, 35.0f, 35.0f, 65.0f, 65.0f, 58.0f};
    printf("Target positions:  %.1f %.1f %.1f %.1f %.1f %.1f deg\n",
           target_pos[0], target_pos[1], target_pos[2], target_pos[3], target_pos[4], target_pos[5]);

    printf("\nGenerating cubic polynomial trajectory...\n");
    std::vector<std::vector<float>> traj;
    generate_trajectory(traj, start_pos, target_pos);
    printf("Done. %zu steps, ~%.1f seconds total\n",
           traj.size(), traj.size() * CYCLE_US / 1000000.0);

    printf("\nTrajectory: start → target (%.1fs) → pause (%.1fs) → done\n",
           MOVE_TIME_S, PAUSE_TIME_S);
    printf("Total duration: %.0f seconds\n\n",
           MOVE_TIME_S + PAUSE_TIME_S);

    size_t step = 0;
    size_t total = traj.size();
    int print_cnt = 0;

    while (running) {
        handSetMode(hand, HAND_MODE_IMPEDANCE);
        handSetPositions(hand, traj[step].data());
        int wkc = handProcess(hand);

        if (++step >= total) {
            printf("\nPosition trajectory finished.\n");
            break;
        }

        if (++print_cnt % 100 == 0) {
            float cur[6];
            handGetPositions(hand, cur);
            printf("[%4ds] pos: %.1f %.1f %.1f %.1f %.1f %.1f | wkc=%d\n",
                   print_cnt * CYCLE_US / 1000000,
                   cur[0], cur[1], cur[2], cur[3], cur[4], cur[5], wkc);
        }

        usleep(CYCLE_US);
    }

    // ===== 力控阶段: 5秒 =====
    printf("\nSwitching to force control mode...\n");
    printf("Target force: 0.15 N on all 5 fingers\n\n");

    int force_steps = (int)(FORCE_TIME_S * 1000000 / CYCLE_US);
    float force_targets[5] = {0.1f, 0.1f, 0.1f, 0.0f, 0.0f};

    for (int i = 0; i < force_steps && running; i++) {
        handSetMode(hand, HAND_MODE_FORCE);
        handSetForces(hand, force_targets);
        int wkc = handProcess(hand);

        if ((i + 1) % 1000 == 0) {
            float cur_force[6];
            float cur_pos[6];
            handGetForces(hand, cur_force);
            handGetPositions(hand, cur_pos);
            printf("[%4ds] FORCE | raw: %.2f %.2f %.2f %.2f %.2f %.2f | pos: %.1f %.1f %.1f %.1f %.1f %.1f | wkc=%d\n",
                   (print_cnt + i + 1) * CYCLE_US / 1000000,
                   cur_force[0], cur_force[1], cur_force[2], cur_force[3], cur_force[4], cur_force[5],
                   cur_pos[0], cur_pos[1], cur_pos[2], cur_pos[3], cur_pos[4], cur_pos[5], wkc);
        }

        usleep(CYCLE_US);
    }

    printf("\nForce control finished.\n");

    // ===== 返回阶段: 三次多项式 → {5,5,5,5,5,5}（仅运动，不保持）=====
    printf("\nSwitching back to impedance mode...\n");

    // 读取当前位置作为返回起点
    float ret_start[6];
    handGetPositions(hand, ret_start);
    printf("Current positions: %.1f %.1f %.1f %.1f %.1f %.1f deg\n",
           ret_start[0], ret_start[1], ret_start[2], ret_start[3], ret_start[4], ret_start[5]);

    float ret_target[6] = {5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f};
    printf("Return target:     %.1f %.1f %.1f %.1f %.1f %.1f deg\n",
           ret_target[0], ret_target[1], ret_target[2], ret_target[3], ret_target[4], ret_target[5]);

    // 仅生成运动段（三次多项式），不加保持段
    int ret_steps = (int)(MOVE_TIME_S * 1000000 / CYCLE_US);
    float T = MOVE_TIME_S;
    std::vector<std::vector<float>> traj_ret;
    for (int i = 0; i < ret_steps; i++) {
        float t = (float)i / ret_steps * T;
        float t2 = t * t;
        float t3 = t2 * t;
        std::vector<float> pos(6);
        for (int f = 0; f < 6; f++) {
            float a0 = ret_start[f];
            float a2 = 3.0f * (ret_target[f] - ret_start[f]) / (T * T);
            float a3 = -2.0f * (ret_target[f] - ret_start[f]) / (T * T * T);
            pos[f] = a0 + a2 * t2 + a3 * t3;
        }
        traj_ret.push_back(pos);
    }
    printf("Return trajectory: %zu steps, %.1f seconds\n\n",
           traj_ret.size(), traj_ret.size() * CYCLE_US / 1000000.0);

    size_t ret_step = 0;
    size_t ret_total = traj_ret.size();

    while (running) {
        handSetMode(hand, HAND_MODE_IMPEDANCE);
        handSetPositions(hand, traj_ret[ret_step].data());
        int wkc = handProcess(hand);

        if (++ret_step >= ret_total) {
            printf("\nReturn trajectory finished.\n");
            break;
        }

        if (++print_cnt % 100 == 0) {
            float cur[6];
            handGetPositions(hand, cur);
            printf("[%4ds] pos: %.1f %.1f %.1f %.1f %.1f %.1f | wkc=%d\n",
                   print_cnt * CYCLE_US / 1000000,
                   cur[0], cur[1], cur[2], cur[3], cur[4], cur[5], wkc);
        }

        usleep(CYCLE_US);
    }

    printf("\nClosing...\n");
    handClose(hand);
    printf("Done\n");
    return 0;
}
