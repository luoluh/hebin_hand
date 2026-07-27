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

volatile int running = 1;

void signal_handler(int sig) {
    (void)sig;
    running = 0;
}

static void generate_trajectory(std::vector<std::vector<float>>& traj) {
    traj.clear();

    float mid[6] = {20.0f, 30.0f, 30.0f, 35.0f, 35.0f, 58.0f};
    float amp[6]  = {15.0f, 20.0f, 20.0f, 30.0f, 30.0f, 0.0f};

    int move_steps  = (int)(MOVE_TIME_S * 1000000 / CYCLE_US);
    int pause_steps = (int)(PAUSE_TIME_S * 1000000 / CYCLE_US);

    float max_pos[6], min_pos[6];
    for (int f = 0; f < 6; f++) {
        max_pos[f] = mid[f] + amp[f];
        min_pos[f] = mid[f] - amp[f];
    }

    for (int i = 0; i < move_steps; i++) {
        float theta = (float)i / move_steps * (float)M_PI - (float)M_PI_2;
        float s = sinf(theta);
        std::vector<float> pos(6);
        for (int f = 0; f < 6; f++) pos[f] = mid[f] + amp[f] * s;
        traj.push_back(pos);
    }
    for (int i = 0; i < pause_steps; i++)
        traj.push_back(std::vector<float>(max_pos, max_pos + 6));
    for (int i = 0; i < move_steps; i++) {
        float theta = (float)i / move_steps * (float)M_PI + (float)M_PI_2;
        float s = sinf(theta);
        std::vector<float> pos(6);
        for (int f = 0; f < 6; f++) pos[f] = mid[f] + amp[f] * s;
        traj.push_back(pos);
    }
    for (int i = 0; i < pause_steps; i++)
        traj.push_back(std::vector<float>(min_pos, min_pos + 6));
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

    printf("Generating trajectory...\n");
    std::vector<std::vector<float>> traj;
    generate_trajectory(traj);
    printf("Done. %zu steps, ~%.1f seconds total\n",
           traj.size(), traj.size() * CYCLE_US / 1000000.0);

    printf("\nThumb bend:      10 - 50 deg\n");
    printf("Thumb swing:     50 deg (fixed)\n");
    printf("Other fingers:    5 - 65 deg\n");
    printf("Period: %.0f+3+%.0f+3 = %.0f seconds\n\n",
           MOVE_TIME_S, MOVE_TIME_S, MOVE_TIME_S * 2 + PAUSE_TIME_S * 2);

    size_t step = 0;
    size_t total = traj.size();
    int print_cnt = 0;

    while (running) {
        handSetMode(hand, HAND_MODE_IMPEDANCE);
        handSetPositions(hand, traj[step].data());
        int wkc = handProcess(hand);

        if (++step >= total) step = 0;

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
