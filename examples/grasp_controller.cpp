/**
 * EC Hand 抓取姿势键盘控制器
 * ========================================
 * 按键 0-9: 触发对应抓取姿势
 * [+]/[-]: 调整速度
 * [R]    : 持续记录模式(10分钟)
 * [M]    : 手动打标记行
 * [Q]    : 退出
 *
 * EC 可测数据:
 *   ✅ 关节实际位置 (handGetPositions, 度)
 *   ✅ 电流 (handGetCurrents, A, 5路)
 *   ✅ 力 (handGetForces, N, 5路)
 *   ✅ 速度 (handGetVelocities, deg/s, 6路)
 *   ❌ 温度 (无传感器)
 *
 * CSV: timestamp, event, pose_key, pose_name,
 *      target_pose_deg, actual_positions_deg,
 *      currents_A, forces_N, velocities_dps, note
 *
 * 编译: build.sh (自动编译 examples/ 下所有 .cpp)
 * 运行: sudo ./build/grasp_controller <网口名>
 */

#include "hand_controller.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <termios.h>
#include <signal.h>
#include <ctype.h>

// ── 全局 ────────────────────────────────────
volatile int running = 1;
HandController hand = NULL;

void on_signal(int s) { running = 0; }

// ── 终端 ────────────────────────────────────
static struct termios old_tty;

void tty_raw() {
    struct termios t;
    tcgetattr(STDIN_FILENO, &t);
    old_tty = t;
    t.c_lflag &= ~(ICANON | ECHO);
    t.c_cc[VMIN] = 0; t.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSANOW, &t);
}
void tty_restore() { tcsetattr(STDIN_FILENO, TCSANOW, &old_tty); }

// ── 姿势定义 (L6 0-255, 运行时换算为 EC 度) ──
#define N_POSE 10

typedef struct {
    const char *key, *name, *objects;
    int l6[6];   // [拇弯,拇侧,食指,中指,无名,小指]  0-255, 255=张
} Pose;

static const Pose poses[N_POSE] = {
    {"0","张开OPEN",      "复位",              {255,250,255,255,255,255}},
    {"1","指尖捏PINCH",   "硬币/钥匙/螺丝",     { 35, 25,130,255,255,255}},
    {"2","三指捏TRIPOD",  "笔/数据线/试管",     { 50, 35,120,120,255,255}},
    {"3","小球包络SPH_S", "乒乓球/草莓",        { 90, 45, 90, 90, 90, 90}},
    {"4","中球包络SPH_M", "网球/橘子/鸡蛋",     {130, 55,130,130,130,130}},
    {"5","圆柱抓取CYL",   "水杯/罐子",          {110, 70,110,110,110,110}},
    {"6","钩状HOOK",      "提手/把手",          {220,120, 70, 70, 70, 70}},
    {"7","侧捏LATERAL",   "卡片/薄片",          { 40,120,180,255,255,255}},
    {"8","半握拳POW_H",   "不规则/非刚性物体",   {100, 30, 50, 50, 50, 50}},
    {"9","全握拳FIST",    "大物体/极限测试",     { 79, 11,  0,  0,  0,  0}},
};

// L6→EC 换算: L6[0]=拇弯→EC[0], L6[1]=拇侧→EC[5], L6[2-5]=四指→EC[1-4]
// L6 255=张开→EC 0°   L6 0=闭合→EC max°
static void l6_to_ec(const int l6[6], float ec[6]) {
    ec[0] = 60.0f * (1.0f - l6[0]/255.0f);  // thumb bend
    ec[1] = 75.0f * (1.0f - l6[2]/255.0f);  // index
    ec[2] = 75.0f * (1.0f - l6[3]/255.0f);  // middle
    ec[3] = 75.0f * (1.0f - l6[4]/255.0f);  // ring
    ec[4] = 75.0f * (1.0f - l6[5]/255.0f);  // little
    ec[5] = 60.0f * (1.0f - l6[1]/255.0f);  // thumb side
}

// ── CSV ─────────────────────────────────────
static FILE *g_csv = NULL;

static void csv_row(const char *evt, const Pose *p, const float tgt[6],
                    const float pos[6], const float cur[5], const float frc[5],
                    const float vel[6], const char *note) {
    if (!g_csv) return;
    char ts[32]; time_t now = time(NULL);
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", localtime(&now));

    fprintf(g_csv, "%s,%s,%s,%s,", ts, evt, p->key, p->name);
    fprintf(g_csv, "\"[%.1f,%.1f,%.1f,%.1f,%.1f,%.1f]\",",
            tgt[0],tgt[1],tgt[2],tgt[3],tgt[4],tgt[5]);
    fprintf(g_csv, "\"[%.1f,%.1f,%.1f,%.1f,%.1f,%.1f]\",",
            pos[0],pos[1],pos[2],pos[3],pos[4],pos[5]);
    fprintf(g_csv, "\"[%.3f,%.3f,%.3f,%.3f,%.3f]\",",
            cur[0],cur[1],cur[2],cur[3],cur[4]);
    fprintf(g_csv, "\"[%.3f,%.3f,%.3f,%.3f,%.3f]\",",
            frc[0],frc[1],frc[2],frc[3],frc[4]);
    fprintf(g_csv, "\"[%.1f,%.1f,%.1f,%.1f,%.1f,%.1f]\",",
            vel[0],vel[1],vel[2],vel[3],vel[4],vel[5]);
    fprintf(g_csv, "%s\n", note ? note : "");
    fflush(g_csv);
}

static void csv_init() {
    g_csv = fopen("grasp_log_ec.csv", "a");
    if (!g_csv) return;
    fseek(g_csv, 0, SEEK_END);
    if (ftell(g_csv) == 0)
        fprintf(g_csv, "timestamp,event,pose_key,pose_name,"
                "target_pose_deg,actual_positions_deg,"
                "currents_A,forces_N,velocities_dps,note\n");
}

// ── UI ──────────────────────────────────────
static void cls() { printf("\033[2J\033[H"); }

static void render(int idx, const char *msg) {
    cls();
    printf("╔══════════════════════════════════════════════════════╗\n");
    printf("║        EC Hand 抓取姿势控制器                         ║\n");
    printf("╠══════════════════════════════════════════════════════╣\n");
    for (int i = 0; i < N_POSE; i++)
        printf("║  [%s] %-18s %-30s%s ║\n",
               poses[i].key, poses[i].name, poses[i].objects,
               (i==idx)?" ◀":"  ");
    printf("╠══════════════════════════════════════════════════════╣\n");
    printf("║  [+]加速 [-]减速  [R]记录  [M]标记  [Q]退出        ║\n");
    if (msg && *msg) printf("║  %-50s ║\n", msg);
    printf("║  当前: %-25s                          ║\n", poses[idx].name);
    printf("║  传感器: ✅位置 ✅电流(5路) ✅力(5路) ✅速度     ║\n");
    printf("╚══════════════════════════════════════════════════════╝\n");
}

// ── 读取所有传感器 ──────────────────────────
static void read_all(float pos[6], float cur[5], float frc[5], float vel[6]) {
    if (hand) {
        handGetPositions(hand, pos);
        handGetCurrents(hand, cur);
        handGetForces(hand, frc);
        handGetVelocities(hand, vel);
    } else {
        memset(pos, 0, sizeof(float)*6);
        memset(cur, 0, sizeof(float)*5);
        memset(frc, 0, sizeof(float)*5);
        memset(vel, 0, sizeof(float)*6);
    }
}

// ── main ────────────────────────────────────
int main(int argc, char *argv[]) {
    const char *ifn = (argc > 1) ? argv[1] : "eth0";
    int idx = 0;
    float tgt[6], pos[6], cur[5], frc[5], vel[6];
    l6_to_ec(poses[0].l6, tgt);

    csv_init();

    printf("连接 EC Hand (网口: %s) …\n", ifn);
    hand = handInit(ifn, 1);
    if (hand && handIsOperational(hand)) {
        handInitMode(hand, HAND_MODE_POSITION);
        printf("  ✅ 连接成功\n");
    } else {
        printf("  ❌ 连接失败 → 离线模式\n");
        hand = NULL;
    }

    read_all(pos, cur, frc, vel);
    csv_row("START", &poses[0], tgt, pos, cur, frc, vel, "session_start");

    signal(SIGINT, on_signal);
    tty_raw();
    render(idx, "就绪");

    while (running) {
        char c = 0;
        if (read(STDIN_FILENO, &c, 1) > 0) {
            switch (c) {
            case '0'...'9':
                idx = c - '0';
                l6_to_ec(poses[idx].l6, tgt);
                usleep(200000);  // 等手响应
                read_all(pos, cur, frc, vel);
                csv_row("POSE", &poses[idx], tgt, pos, cur, frc, vel, "");
                render(idx, "");
                break;

            case '+': case '=':
                render(idx, "速度+ (EC不支持速度调整)");
                break;

            case '-':
                render(idx, "速度- (EC不支持速度调整)");
                break;

            case 'r': case 'R': {
                csv_row("RECORD_START", &poses[idx], tgt, pos, cur, frc, vel, "duration_10min");
                render(idx, "⏱ 10分钟记录 (按Q中断) …");

                time_t t0 = time(NULL); int n = 0;
                while (time(NULL) - t0 < 600) {
                    read_all(pos, cur, frc, vel);
                    char buf[32];
                    snprintf(buf, sizeof(buf), "elapsed_%lds", time(NULL)-t0);
                    csv_row("RECORD", &poses[idx], tgt, pos, cur, frc, vel, buf);
                    n++;
                    char st[64];
                    snprintf(st, sizeof(st), "⏱ [%d] %lds/%lds",
                             n, time(NULL)-t0, 600L);
                    render(idx, st);

                    char q;
                    if (read(STDIN_FILENO, &q, 1) > 0 && (q=='q'||q=='Q')) break;
                    sleep(1);
                }
                csv_row("RECORD_END", &poses[idx], tgt, pos, cur, frc, vel, "");
                char dn[32];
                snprintf(dn, sizeof(dn), "✓ 完成:%d条", n);
                render(idx, dn);
                break;
            }

            case 'm': case 'M':
                read_all(pos, cur, frc, vel);
                csv_row("MARK", &poses[idx], tgt, pos, cur, frc, vel, "manual_mark");
                {
                    char mb[32]; time_t nw = time(NULL);
                    strftime(mb, sizeof(mb), "🏷 标记 @ %H:%M:%S", localtime(&nw));
                    render(idx, mb);
                }
                break;

            case 'q': case 'Q':
                running = 0;
                break;
            }
        }

        if (hand) {
            handSetMode(hand, HAND_MODE_POSITION);
            handSetPositions(hand, tgt);
            handProcess(hand);
        }
        usleep(1000);
    }

    read_all(pos, cur, frc, vel);
    csv_row("QUIT", &poses[idx], tgt, pos, cur, frc, vel, "session_end");

    if (hand) {
        l6_to_ec(poses[0].l6, tgt);
        for (int i = 0; i < 100; i++) {
            handSetMode(hand, HAND_MODE_POSITION);
            handSetPositions(hand, tgt);
            handProcess(hand);
            usleep(1000);
        }
        handClose(hand);
    }

    tty_restore();
    if (g_csv) { fclose(g_csv); g_csv = NULL; }
    printf("\n数据 → grasp_log_ec.csv\n退出.\n");
    return 0;
}
