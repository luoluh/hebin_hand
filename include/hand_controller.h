/**
 * @file hand_controller.h
 * @brief 灵巧手控制器接口 - 独立版本
 */

#ifndef HAND_CONTROLLER_H
#define HAND_CONTROLLER_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// 控制模式
#define HAND_MODE_POSITION    409   //位置控制模式
#define HAND_MODE_FORCE       402   //力控模式
#define HAND_MODE_IMPEDANCE   403   //阻抗模式
#define HAND_MODE_PLANNERPOS  405   

// 手指数量
#define HAND_FINGER_COUNT 6

// 阻抗模式参数定义
#define IMPEDANCE_SOFT        1    // 软阻抗模式
#define IMPEDANCE_MEDIUM      2    // 中等阻抗模式
#define IMPEDANCE_HARD        3    // 硬阻抗模式

// 错误码
#define HAND_OK               0
#define HAND_ERR_INIT        -1
#define HAND_ERR_CONFIG      -2
#define HAND_ERR_NOT_OP      -3
#define HAND_ERR_PARAM       -4

/**
 * @brief 灵巧手控制器句柄
 */
typedef void* HandController;

/**
 * @brief 初始化灵巧手控制器
 * 通过EtherCAT网络接口初始化并连接灵巧手设备，建立通信链路
 * @param ifname 网络接口名称，如"eth0"、"enp0s31f6"等
 * @note 参数示例 const char* ifname = "eth0";
 * @param slaveId 从站ID，单从站设备默认通常为1，如有多个从站可根据实际顺序调整
 * @note 参数示例 int slaveId = 1;
 * @return 成功返回控制器句柄，失败返回NULL
 * @par 示例代码
 * @code
 * HandController hand = handInit("eth0", 1);
 * if (hand == NULL) {
 *     printf("Failed to initialize hand controller\n");
 *     return -1;
 * }
 * @endcode
 */
HandController handInit(const char* ifname, int slaveId);

/**
 * @brief 关闭灵巧手控制器
 * 断开与灵巧手的通信连接，释放相关资源
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @return 无返回值
 * @par 示例代码
 * @code
 * HandController hand = handInit("eth0", 1);
 * // ... 使用灵巧手 ...
 * handClose(hand);
 * @endcode
 */
void handClose(HandController ctrl);

/**
 * @brief 检查灵巧手是否处于运行状态
 * 查询灵巧手当前是否处于可操作的运行状态
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @return 返回true表示处于运行状态，返回false表示未运行或异常
 * @par 示例代码
 * @code
 * HandController hand = handInit("eth0", 1);
 * if (handIsOperational(hand)) {
 *     printf("Hand is operational\n");
 * } else {
 *     printf("Hand is not operational\n");
 * }
 * @endcode
 */
bool handIsOperational(HandController ctrl);

/**
 * @brief 设置灵巧手控制模式
 * 切换灵巧手的工作模式，支持位置控制、力控制和阻抗控制三种模式
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @param mode 控制模式，可选值：HAND_MODE_POSITION(位置模式)、HAND_MODE_FORCE(力控模式)、HAND_MODE_IMPEDANCE(阻抗模式)
 * @note 参数示例 int mode = HAND_MODE_POSITION;
 * @return 成功返回 HAND_OK(0)，失败返回对应错误代码
 * @par 示例代码
 * @code
 * HandController hand = handInit("eth0", 1);
 * int ret = handSetMode(hand, HAND_MODE_POSITION);
 * if (ret == HAND_OK) {
 *     printf("Mode set successfully\n");
 * }
 * @endcode
 */
int handSetMode(HandController ctrl, int mode);

/**
 * @brief 设置机械手各关节手指位置
 * 使机械手各关节运动到期望位置
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit(argv[1], 1);
 * @param positions 机械手目标手指关节角度，单位度/° ，长度必须为6(针对六主动自由度系列机械手)
 * @note 参数示例 float positions[6] = {30.0f, 40.0f, 40.0f, 40.0f, 40.0f, 30.0f}; 
 * 各手指关节运动范围：[0]大拇指弯曲(0-60°), [1-4]其他四指(0-75°), [5]大拇指侧摆(0-60°)
 * 可通过getHandSoftLimitRange()函数查询软限位
 * @return 成功返回 HAND_OK(0)，失败返回对应错误代码
 * @par 示例代码
 * @code
 * float positions[6] = {30.0f, 40.0f, 40.0f, 40.0f, 40.0f, 30.0f};
 * HandController hand = handInit(argv[1], 1);
 * handSetMode(hand, HAND_MODE_POSITION);
 * handSetPositions(hand, positions);
 * handProcess(hand);
 * @endcode
 */
int handSetPositions(HandController ctrl, const float* positions);

/**
 * @brief 设置机械手各手指力控目标力矩
 * 在力控模式下设置各手指的目标输出力矩
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @param forces 各手指指根目标力矩，单位N·m，长度为5，范围0.15-0.5 N·m
 * @note 参数示例 float forces[5] = {0.3f, 0.35f, 0.35f, 0.0f, 0.0f};
 * 力控模式需先通过handSetMode()切换到HAND_MODE_FORCE模式
 * 输入值为0表示不控制该手指，小于0.15按0.15处理，大于0.5按0.5处理
 * @return 成功返回 HAND_OK(0)，失败返回对应错误代码
 * @par 示例代码
 * @code
 * float forces[5] = {0.3f, 0.35f, 0.35f, 0.0f, 0.0f};  // 只控制前三指
 * HandController hand = handInit("eth0", 1);
 * handSetMode(hand, HAND_MODE_FORCE);
 * handSetForces(hand, forces);
 * handProcess(hand);
 * @endcode
 */
int handSetForces(HandController ctrl, const float* forces);

/**
 * @brief 获取机械手各关节当前实际位置
 * 读取机械手各关节的实时位置反馈值
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @param positions 用于存储返回的位置数据，单位度/°，长度必须为6
 * @note 参数示例 float positions[6];
 * @return 成功返回 HAND_OK(0)，失败返回对应错误代码
 * @par 示例代码
 * @code
 * float positions[6];
 * HandController hand = handInit("eth0", 1);
 * handProcess(hand);
 * int ret = handGetPositions(hand, positions);
 * if (ret == HAND_OK) {
 *     printf("Finger 1 position: %.2f degrees\n", positions[0]);
 * }
 * @endcode
 */
int handGetPositions(HandController ctrl, float* positions);

/**
 * @brief 获取机械手各关节当前速度
 * 读取机械手各关节的实时速度反馈值
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @param velocities 用于存储返回的速度数据，单位度/秒，长度必须为6
 * @note 参数示例 float velocities[6];
 * @return 成功返回 HAND_OK(0)，失败返回对应错误代码
 * @par 示例代码
 * @code
 * float velocities[6];
 * HandController hand = handInit("eth0", 1);
 * handProcess(hand);
 * int ret = handGetVelocities(hand, velocities);
 * if (ret == HAND_OK) {
 *     printf("Finger 1 velocity: %.2f deg/s\n", velocities[0]);
 * }
 * @endcode
 */
int handGetVelocities(HandController ctrl, float* velocities);

/**
 * @brief 获取机械手各手指当前输出力
 * 读取机械手各手指的实时力反馈值
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @param forces 用于存储返回的力数据，单位牛顿/N，长度为5
 * @note 参数示例 float forces[5];
 * @return 成功返回 HAND_OK(0)，失败返回对应错误代码
 * @par 示例代码
 * @code
 * float forces[5];
 * HandController hand = handInit("eth0", 1);
 * handProcess(hand);
 * int ret = handGetForces(hand, forces);
 * if (ret == HAND_OK) {
 *     printf("Finger 1 force: %.2f N\n", forces[0]);
 * }
 * @endcode
 */
int handGetForces(HandController ctrl, float* forces);

/**
 * @brief 获取机械手各手指当前电流
 * 读取机械手各手指驱动电机的实时电流值
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @param currents 用于存储返回的电流数据，单位安培/A，长度为5
 * @note 参数示例 float currents[5];
 * @return 成功返回 HAND_OK(0)，失败返回对应错误代码
 * @par 示例代码
 * @code
 * float currents[5];
 * HandController hand = handInit("eth0", 1);
 * handProcess(hand);
 * int ret = handGetCurrents(hand, currents);
 * if (ret == HAND_OK) {
 *     printf("Finger 1 current: %.2f A\n", currents[0]);
 * }
 * @endcode
 */
int handGetCurrents(HandController ctrl, float* currents);

/**
 * @brief 处理EtherCAT通信数据
 * 在实时控制循环中调用，负责发送和接收EtherCAT数据包
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @return 返回工作计数器(Working Counter)，用于判断通信质量
 * @par 示例代码
 * @code
 * HandController hand = handInit("eth0", 1);
 * while (running) {
 *     handSetPositions(hand, target_positions);
 *     int wkc = handProcess(hand);
 *     handGetPositions(hand, current_positions);
 *     usleep(1000); // 1ms周期
 * }
 * @endcode
 */
int handProcess(HandController ctrl);

/**
 * @brief 获取EtherCAT网络中的从站数量
 * 查询当前EtherCAT网络中检测到的从站设备数量
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @return 返回从站数量，失败返回0
 * @par 示例代码
 * @code
 * HandController hand = handInit("eth0", 1);
 * int count = handGetSlaveCount(hand);
 * printf("Detected %d slave(s)\n", count);
 * @endcode
 */
int handGetSlaveCount(HandController ctrl);

/**
 * @brief 获取错误信息
 * 获取最近一次操作的错误描述信息
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @return 返回错误信息字符串指针
 * @par 示例代码
 * @code
 * HandController hand = handInit("eth0", 1);
 * if (hand == NULL) {
 *     printf("Error: %s\n", handGetError(hand));
 * }
 * @endcode
 */
const char* handGetError(HandController ctrl);

/**
 * @brief 获取机械手当前控制模式
 * 通过读取Statusword(0x6041)来判断当前的控制模式
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @param mode 用于存储返回的控制模式，可能值：401(位置)、402(力控)、403(阻抗)、405(轨迹位置)
 * @note 参数示例 int mode;
 * @return 成功返回 HAND_OK(0)，失败返回对应错误代码
 * @par 示例代码
 * @code
 * int mode;
 * HandController hand = handInit("eth0", 1);
 * int ret = handGetMode(hand, &mode);
 * if (ret == HAND_OK) {
 *     printf("当前模式: %d\n", mode);
 * }
 * @endcode
 */
int handGetMode(HandController ctrl, int* mode);

/**
 * @brief 初始化设置机械手控制模式（使用SDO，较慢但可靠）
 * 用于第一次切换模式或需要确保模式切换成功的场景
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @param mode 控制模式，可选值：HAND_MODE_POSITION(位置模式)、HAND_MODE_FORCE(力控模式)、HAND_MODE_IMPEDANCE(阻抗模式)
 * @note 参数示例 int mode = HAND_MODE_FORCE;
 * @return 成功返回 HAND_OK(0)，失败返回对应错误代码
 * @par 示例代码
 * @code
 * HandController hand = handInit("eth0", 1);
 * // 第一次切换模式，使用SDO确保成功
 * int ret = handInitMode(hand, HAND_MODE_FORCE);
 * if (ret == HAND_OK) {
 *     printf("模式初始化成功\n");
 * }
 * // 之后在循环中使用快速的handSetMode()
 * while (running) {
 *     handSetMode(hand, HAND_MODE_FORCE);  // 快速PDO方式
 *     handSetForces(hand, forces);
 *     handProcess(hand);
 * }
 * @endcode
 */
int handInitMode(HandController ctrl, int mode);

/**
 * @brief 获取机械手各关节软限位范围
 * 查询机械手各关节的软件限位范围，用于安全控制
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @param minLimits 用于存储返回的最小限位数据，单位度/°，长度必须为6，所有关节最小值均为0
 * @note 参数示例 float minLimits[6];
 * @param maxLimits 用于存储返回的最大限位数据，单位度/°，长度必须为6
 *                  [0]大拇指弯曲最大值，[1]大拇指侧摆最大值，[2-5]其他四指最大值
 * @note 参数示例 float maxLimits[6];
 * @return 成功返回 HAND_OK(0)，失败返回对应错误代码
 * @par 示例代码
 * @code
 * float minLimits[6], maxLimits[6];
 * HandController hand = handInit("eth0", 1);
 * int ret = getHandSoftLimitRange(hand, minLimits, maxLimits);
 * if (ret == HAND_OK) {
 *     printf("Thumb bend range: [%.2f, %.2f] degrees\n", minLimits[0], maxLimits[0]);
 *     printf("Thumb swing range: [%.2f, %.2f] degrees\n", minLimits[1], maxLimits[1]);
 *     printf("Other fingers range: [%.2f, %.2f] degrees\n", minLimits[2], maxLimits[2]);
 * }
 * @endcode
 */

int getHandSoftLimitRange(HandController ctrl, float* minLimits, float* maxLimits);

/**
 * @brief 执行机械手零位标定
 * 对机械手进行零位标定，建立关节位置基准
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @return 成功返回 HAND_OK(0)，失败返回对应错误代码
 * @warning 标定过程中机械手会运动，请确保周围环境安全
 * @par 示例代码
 * @code
 * HandController hand = handInit("eth0", 1);
 * printf("Starting zero calibration...\n");
 * int ret = setZeroCalibration(hand);
 * if (ret == HAND_OK) {
 *     printf("Calibration completed successfully\n");
 * } else {
 *     printf("Calibration failed\n");
 * }
 * @endcode
 */
int setZeroCalibration(HandController ctrl);

/**
 * @brief 清除机械手错误状态
 * 清除机械手的错误标志，尝试恢复正常运行状态
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @return 成功返回 HAND_OK(0)，失败返回对应错误代码
 * @par 示例代码
 * @code
 * HandController hand = handInit("eth0", 1);
 * if (!handIsOperational(hand)) {
 *     printf("Hand error detected, clearing...\n");
 *     int ret = clearHandError(hand);
 *     if (ret == HAND_OK) {
 *         printf("Error cleared\n");
 *     }
 * }
 * @endcode
 */
int clearHandError(HandController ctrl);

/**
 * @brief 设置机械手阻抗模式参数
 * 在阻抗控制模式下设置所有手指的阻抗特性
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @param impedanceLevel 阻抗等级，可选值：IMPEDANCE_SOFT(1-软)、IMPEDANCE_MEDIUM(2-中)、IMPEDANCE_HARD(3-硬)
 * @note 参数示例 int impedanceLevel = IMPEDANCE_MEDIUM;
 * @return 成功返回 HAND_OK(0)，失败返回对应错误代码
 * @par 示例代码
 * @code
 * HandController hand = handInit("eth0", 1);
 * handSetMode(hand, HAND_MODE_IMPEDANCE);
 * int ret = setImpedanceMode(hand, IMPEDANCE_SOFT);
 * if (ret == HAND_OK) {
 *     printf("Impedance mode set successfully\n");
 * }
 * handProcess(hand);
 * @endcode
 */
int setImpedanceMode(HandController ctrl, int impedanceLevel);

/**
 * @brief 获取机械手当前阻抗模式参数
 * 读取当前的阻抗等级设置
 * @param ctrl 机械手控制句柄
 * @note 参数示例 HandController hand = handInit("eth0", 1);
 * @param impedanceLevel 用于存储返回的阻抗等级数据，可能值：1(软)、2(中)、3(硬)
 * @note 参数示例 int impedanceLevel;
 * @return 成功返回 HAND_OK(0)，失败返回对应错误代码
 * @par 示例代码
 * @code
 * int impedanceLevel;
 * HandController hand = handInit("eth0", 1);
 * int ret = getImpedanceMode(hand, &impedanceLevel);
 * if (ret == HAND_OK) {
 *     printf("Current impedance: %d\n", impedanceLevel);
 * }
 * @endcode
 */
int getImpedanceMode(HandController ctrl, int* impedanceLevel);

#ifdef __cplusplus
}
#endif

#endif // HAND_CONTROLLER_H
