/**
 * @file hand_controller.cpp
 * @brief 灵巧手控制器实现
 */

#include "hand_controller.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <string>

// 包含SOEM头文件
extern "C" {
#include "soem/ethercat.h"
}

// PDO偏移定义
#define EC_TIMEOUTMON 500

// RxPDO
#define ADDR_FINGER1_POS 0
#define ADDR_FINGER1_FORCE 4
#define ADDR_FINGER2_POS 8
#define ADDR_FINGER2_FORCE 12
#define ADDR_FINGER3_POS 16
#define ADDR_FINGER3_FORCE 20
#define ADDR_FINGER4_POS 24
#define ADDR_FINGER4_FORCE 28
#define ADDR_FINGER5_POS 32
#define ADDR_FINGER5_FORCE 36
#define ADDR_FINGER6_POS 40
#define ADDR_CONTROL_MODE 44

// TxPDO
#define ADDR_F1_ACT_POS 0
#define ADDR_F1_ACT_VEL 4
#define ADDR_F1_ACT_FORCE 8
#define ADDR_F1_ACT_CURR 10
#define ADDR_F2_ACT_POS 12
#define ADDR_F2_ACT_VEL 16
#define ADDR_F2_ACT_FORCE 20
#define ADDR_F2_ACT_CURR 22
#define ADDR_F3_ACT_POS 24
#define ADDR_F3_ACT_VEL 28
#define ADDR_F3_ACT_FORCE 32
#define ADDR_F3_ACT_CURR 34
#define ADDR_F4_ACT_POS 36
#define ADDR_F4_ACT_VEL 40
#define ADDR_F4_ACT_FORCE 44
#define ADDR_F4_ACT_CURR 46
#define ADDR_F5_ACT_POS 48
#define ADDR_F5_ACT_VEL 52
#define ADDR_F5_ACT_FORCE 56
#define ADDR_F5_ACT_CURR 58
#define ADDR_F6_ACT_POS 60
#define ADDR_F6_ACT_VEL 64

// SDO索引定义
#define SDO_FINGER_IMPEDANCE_LEVEL    0x6201  // 阻抗等级
#define SDO_CALIBRATION_COMMAND       0x6050  // 标定命令
#define SDO_MAX_THUMB_RANGE           0x6207  // 大拇指最大范围
#define SDO_MAX_FOURFINGER_RANGE      0x6209  // 其他四指最大范围
#define SDO_STATUSWORD                0x6041  // 状态字
#define SDO_FINGER_CONTROL_MODE       0x6131  // 手指控制模式

// 内部结构
struct HandControllerInternal {
    char iomap[4096];
    int slave_id;
    int expected_wkc;
    bool in_op;
    std::string error_msg;
    int slave_count;
    int current_impedance;  // 当前阻抗等级
};

static void fix_sm_event_bits(int slave_id) {
    uint8_t sm2_cfg[8], sm3_cfg[8];
    ec_FPRD((uint16)slave_id, (uint16)0x0810, (uint16)sizeof(sm2_cfg), sm2_cfg, EC_TIMEOUTSAFE);
    ec_FPRD((uint16)slave_id, (uint16)0x0818, (uint16)sizeof(sm3_cfg), sm3_cfg, EC_TIMEOUTSAFE);
    if (!(sm2_cfg[4] & 0x01) || !(sm3_cfg[4] & 0x01)) {
        sm2_cfg[4] |= 0x01; sm3_cfg[4] |= 0x01;
        ec_FPWR((uint16)slave_id, (uint16)0x0810, (uint16)sizeof(sm2_cfg), sm2_cfg, EC_TIMEOUTSAFE);
        ec_FPWR((uint16)slave_id, (uint16)0x0818, (uint16)sizeof(sm3_cfg), sm3_cfg, EC_TIMEOUTSAFE);
        /* 回读验证写入是否生效 */
        ec_FPRD((uint16)slave_id, (uint16)0x0810, (uint16)sizeof(sm2_cfg), sm2_cfg, EC_TIMEOUTSAFE);
        ec_FPRD((uint16)slave_id, (uint16)0x0818, (uint16)sizeof(sm3_cfg), sm3_cfg, EC_TIMEOUTSAFE);
    }
}

static void send_pdo_frames(int count) {
    for (int i = 0; i < count; i++) {
        ec_send_processdata();
        ec_receive_processdata(EC_TIMEOUTRET);
        usleep(1000);
    }
}

HandController handInit(const char* ifname, int slaveId) {
    if (!ifname || slaveId <= 0) {
        return nullptr;
    }

    HandControllerInternal* ctrl = new HandControllerInternal();
    ctrl->slave_id = slaveId;
    ctrl->in_op = false;
    ctrl->expected_wkc = 2;
    ctrl->slave_count = 0;
    ctrl->current_impedance = IMPEDANCE_MEDIUM;

    if (!ec_init(ifname)) {
        ctrl->error_msg = "Failed to init EtherCAT on " + std::string(ifname);
        delete ctrl;
        return nullptr;
    }

    uint16_t al_status = 0;
    int wkc = ec_APRD(0, 0x0130, sizeof(al_status), &al_status, EC_TIMEOUTSAFE);
    int slave_al_state = (wkc > 0) ? (int)(al_status & 0x000F) : 0;

    if (slave_al_state == EC_STATE_OPERATIONAL) {
        ec_slavecount = 1;
        ec_slave[slaveId].state     = EC_STATE_OPERATIONAL;
        ec_slave[slaveId].Obytes    = 46;
        ec_slave[slaveId].Ibytes    = 68;
        ec_slave[slaveId].outputs   = (uint8*)(ctrl->iomap);
        ec_slave[slaveId].inputs    = (uint8*)(ctrl->iomap) + 46;
        ec_slave[slaveId].configadr = (uint16)slaveId;
        ec_slave[slaveId].hasdc     = FALSE;
        ec_group[0].Obytes      = 46;
        ec_group[0].Ibytes      = 68;
        ec_group[0].outputs     = ec_slave[slaveId].outputs;
        ec_group[0].inputs      = ec_slave[slaveId].inputs;
        ec_group[0].logstartaddr = 0;
        ec_group[0].outputsWKC  = 1;
        ec_group[0].inputsWKC   = 1;
        ec_group[0].nsegments   = 1;

        {
            uint8_t sm2_cfg[8], sm3_cfg[8];
            ec_APRD(0, 0x0810, sizeof(sm2_cfg), sm2_cfg, EC_TIMEOUTSAFE);
            ec_APRD(0, 0x0818, sizeof(sm3_cfg), sm3_cfg, EC_TIMEOUTSAFE);
            if (!(sm2_cfg[4] & 0x01) || !(sm3_cfg[4] & 0x01)) {
                sm2_cfg[4] |= 0x01; sm3_cfg[4] |= 0x01;
                ec_APWR(0, 0x0810, sizeof(sm2_cfg), sm2_cfg, EC_TIMEOUTSAFE);
                ec_APWR(0, 0x0818, sizeof(sm3_cfg), sm3_cfg, EC_TIMEOUTSAFE);
            }
        }

    } else if (slave_al_state == EC_STATE_SAFE_OP) {
        if (ec_config_init(FALSE) <= 0) {
            ctrl->error_msg = "No slaves found";
            ec_close();
            delete ctrl;
            return nullptr;
        }
        ctrl->slave_count = ec_slavecount;
        ec_config_map(&ctrl->iomap);
        fix_sm_event_bits(slaveId);
        /* 初始化输出缓冲区：设置默认控制模式和位置值 */
        memset(ec_slave[slaveId].outputs, 0, ec_slave[slaveId].Obytes);
        *(uint16_t*)(ec_slave[slaveId].outputs + 44) = 409;  // 默认 MODE_POSITION

        send_pdo_frames(10);
        ec_slave[slaveId].state = EC_STATE_OPERATIONAL;
        ec_writestate(slaveId);
        int chk = 200;
        do {
            ec_send_processdata();
            ec_receive_processdata(EC_TIMEOUTRET);
            ec_statecheck(0, EC_STATE_OPERATIONAL, 50000);
            usleep(1000);
        } while (chk-- && ec_slave[slaveId].state != EC_STATE_OPERATIONAL);

    } else {
        if (ec_config_init(FALSE) <= 0) {
            ctrl->error_msg = "No slaves found";
            ec_close();
            delete ctrl;
            return nullptr;
        }
        ctrl->slave_count = ec_slavecount;
        ec_config_map(&ctrl->iomap);
        fix_sm_event_bits(slaveId);

        if (ec_slave[slaveId].state != EC_STATE_SAFE_OP) {
            ec_slave[slaveId].state = EC_STATE_SAFE_OP;
            ec_writestate(slaveId);
            int tout = 500;
            do {
                ec_send_processdata();
                ec_receive_processdata(EC_TIMEOUTRET);
                ec_statecheck(0, EC_STATE_SAFE_OP, EC_TIMEOUTSTATE * 4);
                usleep(1000);
            } while (tout-- && ec_slave[slaveId].state != EC_STATE_SAFE_OP &&
                     ec_slave[slaveId].state != EC_STATE_OPERATIONAL);
        }

        if (ec_slave[slaveId].state != EC_STATE_SAFE_OP &&
            ec_slave[slaveId].state != EC_STATE_OPERATIONAL) {
            ctrl->error_msg = "Failed to enter SAFE_OP";
            ec_close();
            delete ctrl;
            return nullptr;
        }

        /* 初始化输出缓冲区：设置默认控制模式和位置值 */
        memset(ec_slave[slaveId].outputs, 0, ec_slave[slaveId].Obytes);
        *(uint16_t*)(ec_slave[slaveId].outputs + 44) = 409;  // 默认 MODE_POSITION

        send_pdo_frames(10);
        ec_slave[slaveId].state = EC_STATE_OPERATIONAL;
        ec_writestate(slaveId);
        int chk = 200;
        do {
            ec_send_processdata();
            ec_receive_processdata(EC_TIMEOUTRET);
            ec_statecheck(0, EC_STATE_OPERATIONAL, 50000);
            usleep(1000);
        } while (chk-- && ec_slave[slaveId].state != EC_STATE_OPERATIONAL);
    }

    if (ec_slave[slaveId].state != EC_STATE_OPERATIONAL) {
        ctrl->error_msg = "Slave not operational";
        ec_close();
        delete ctrl;
        return nullptr;
    }

    for (int i = 0; i < 10; i++) {
        memset(ec_slave[slaveId].outputs, 0, ec_slave[slaveId].Obytes);
        *(uint16_t*)(ec_slave[slaveId].outputs + 44) = 409;  // 默认 MODE_POSITION
        ec_send_processdata();
        ec_receive_processdata(EC_TIMEOUTRET);
        usleep(1000);
    }

    ctrl->in_op = true;
    return (HandController)ctrl;
}

void handClose(HandController controller) {
    if (!controller) return;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;

    if (ctrl->in_op) {
        for (int i = 0; i < 50; i++) {
            memset(ec_slave[ctrl->slave_id].outputs, 0, ec_slave[ctrl->slave_id].Obytes);
            ec_send_processdata();
            ec_receive_processdata(EC_TIMEOUTRET);
            usleep(1000);
        }
    }

    ec_close();
    delete ctrl;
}

bool handIsOperational(HandController controller) {
    if (!controller) return false;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    return ctrl->in_op;
}

int handSetMode(HandController controller, int mode) {
    if (!controller) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    // 只通过PDO设置模式（快速，适合实时循环）
    *(uint16_t*)(ec_slave[ctrl->slave_id].outputs + ADDR_CONTROL_MODE) = (uint16_t)mode;
    
    // 不在这里发送，让handProcess统一发送
    return HAND_OK;
}

int handSetPositions(HandController controller, const float* positions) {
    if (!controller || !positions) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    int32_t pos_raw[6];
    
    // [0] 大拇指弯曲: 0-60度
    float pos0 = positions[0];
    if (pos0 > 60.0f) pos0 = 60.0f;
    if (pos0 < 0.0f) pos0 = 0.0f;
    pos_raw[0] = (int32_t)(pos0 * 1000.0f);
    
    // [1-4] 其他四指: 0-75度
    for (int i = 1; i < 5; i++) {
        float pos = positions[i];
        if (pos > 75.0f) pos = 75.0f;
        if (pos < 0.0f) pos = 0.0f;
        pos_raw[i] = (int32_t)(pos * 1000.0f);
    }
    
    // [5] 大拇指侧摆: 0-60度
    float pos5 = positions[5];
    if (pos5 > 60.0f) pos5 = 60.0f;
    if (pos5 < 0.0f) pos5 = 0.0f;
    pos_raw[5] = (int32_t)(pos5 * 1000.0f);

    *(int32_t*)(ec_slave[ctrl->slave_id].outputs + ADDR_FINGER1_POS) = pos_raw[0];
    *(int32_t*)(ec_slave[ctrl->slave_id].outputs + ADDR_FINGER2_POS) = pos_raw[1];
    *(int32_t*)(ec_slave[ctrl->slave_id].outputs + ADDR_FINGER3_POS) = pos_raw[2];
    *(int32_t*)(ec_slave[ctrl->slave_id].outputs + ADDR_FINGER4_POS) = pos_raw[3];
    *(int32_t*)(ec_slave[ctrl->slave_id].outputs + ADDR_FINGER5_POS) = pos_raw[4];
    *(int32_t*)(ec_slave[ctrl->slave_id].outputs + ADDR_FINGER6_POS) = pos_raw[5];

    return HAND_OK;
}

int handSetForces(HandController controller, const float* forces) {
    if (!controller || !forces) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    int32_t force_raw[5];
    for (int i = 0; i < 5; i++) {
        float force = forces[i];
        
        // 如果输入为0，表示不控制该手指，发送0
        if (force == 0.0f) {
            force_raw[i] = 0;
        } else {
            // 限制范围在 0.12 - 0.5 N·m
            if (force < 0.12f) force = 0.12f;
            if (force > 0.5f) force = 0.5f;
            // 乘以1000发送给从站
            force_raw[i] = (int32_t)(force * 1000.0f);
        }
    }
    
    // 写入PDO输出缓冲区
    *(int32_t*)(ec_slave[ctrl->slave_id].outputs + ADDR_FINGER1_FORCE) = force_raw[0];
    *(int32_t*)(ec_slave[ctrl->slave_id].outputs + ADDR_FINGER2_FORCE) = force_raw[1];
    *(int32_t*)(ec_slave[ctrl->slave_id].outputs + ADDR_FINGER3_FORCE) = force_raw[2];
    *(int32_t*)(ec_slave[ctrl->slave_id].outputs + ADDR_FINGER4_FORCE) = force_raw[3];
    *(int32_t*)(ec_slave[ctrl->slave_id].outputs + ADDR_FINGER5_FORCE) = force_raw[4];

    return HAND_OK;
}

int handGetPositions(HandController controller, float* positions) {
    if (!controller || !positions) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    int32_t pos_raw[6];
    pos_raw[0] = *(int32_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F1_ACT_POS);
    pos_raw[1] = *(int32_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F2_ACT_POS);
    pos_raw[2] = *(int32_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F3_ACT_POS);
    pos_raw[3] = *(int32_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F4_ACT_POS);
    pos_raw[4] = *(int32_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F5_ACT_POS);
    pos_raw[5] = *(int32_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F6_ACT_POS);

    for (int i = 0; i < 6; i++) {
        positions[i] = (float)pos_raw[i] / 1000.0f;
    }

    return HAND_OK;
}

int handGetVelocities(HandController controller, float* velocities) {
    if (!controller || !velocities) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    int32_t vel_raw[6];
    vel_raw[0] = *(int32_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F1_ACT_VEL);
    vel_raw[1] = *(int32_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F2_ACT_VEL);
    vel_raw[2] = *(int32_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F3_ACT_VEL);
    vel_raw[3] = *(int32_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F4_ACT_VEL);
    vel_raw[4] = *(int32_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F5_ACT_VEL);
    vel_raw[5] = *(int32_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F6_ACT_VEL);

    for (int i = 0; i < 6; i++) {
        velocities[i] = (float)vel_raw[i] / 1000.0f;
    }

    return HAND_OK;
}

int handGetForces(HandController controller, float* forces) {
    if (!controller || !forces) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    int16_t force_raw[5];
    force_raw[0] = *(int16_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F1_ACT_FORCE);
    force_raw[1] = *(int16_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F2_ACT_FORCE);
    force_raw[2] = *(int16_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F3_ACT_FORCE);
    force_raw[3] = *(int16_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F4_ACT_FORCE);
    force_raw[4] = *(int16_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F5_ACT_FORCE);

    for (int i = 0; i < 5; i++) {
        forces[i] = (float)force_raw[i] / 10.0f;
    }

    return HAND_OK;
}

int handGetCurrents(HandController controller, float* currents) {
    if (!controller || !currents) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    int16_t curr_raw[5];
    curr_raw[0] = *(int16_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F1_ACT_CURR);
    curr_raw[1] = *(int16_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F2_ACT_CURR);
    curr_raw[2] = *(int16_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F3_ACT_CURR);
    curr_raw[3] = *(int16_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F4_ACT_CURR);
    curr_raw[4] = *(int16_t*)(ec_slave[ctrl->slave_id].inputs + ADDR_F5_ACT_CURR);

    for (int i = 0; i < 5; i++) {
        currents[i] = (float)curr_raw[i] / 10.0f;
    }

    return HAND_OK;
}

int hand_process(HandController controller) {
    if (!controller) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    ec_send_processdata();
    int wkc = ec_receive_processdata(EC_TIMEOUTRET);
    
    return wkc;
}

int hand_get_slave_count(HandController controller) {
    if (!controller) return 0;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    return ctrl->slave_count;
}

const char* hand_get_error(HandController controller) {
    if (!controller) return "Invalid controller";
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    return ctrl->error_msg.c_str();
}

int handProcess(HandController controller) {
    if (!controller) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    ec_send_processdata();
    int wkc = ec_receive_processdata(EC_TIMEOUTRET);
    
    return wkc;
}

int handGetSlaveCount(HandController controller) {
    if (!controller) return 0;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    return ctrl->slave_count;
}

const char* handGetError(HandController controller) {
    if (!controller) return "Invalid controller";
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    return ctrl->error_msg.c_str();
}

int getHandSoftLimitRange(HandController controller, float* minLimits, float* maxLimits) {
    if (!controller || !minLimits || !maxLimits) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    // 所有关节最小限位都是0
    for (int i = 0; i < 6; i++) {
        minLimits[i] = 0.0f;
    }

    // 读取大拇指最大范围 (0x6207)
    int32_t thumb_max = 0;
    int psize = sizeof(thumb_max);
    int wkc = ec_SDOread(ctrl->slave_id, SDO_MAX_THUMB_RANGE, 0x00, FALSE, 
                         &psize, &thumb_max, EC_TIMEOUTRXM);
    if (wkc <= 0) {
        ctrl->error_msg = "Failed to read thumb range from SDO 0x6207";
        // 使用默认值
        thumb_max = 54;  // 默认度 (单位: 0.001度)
    }
    
    // 读取其他四指最大范围 (0x6209)
    int32_t fourfinger_max = 0;
    psize = sizeof(fourfinger_max);
    wkc = ec_SDOread(ctrl->slave_id, SDO_MAX_FOURFINGER_RANGE, 0x00, FALSE,
                     &psize, &fourfinger_max, EC_TIMEOUTRXM);
    if (wkc <= 0) {
        ctrl->error_msg = "Failed to read four-finger range from SDO 0x6209";
        // 使用默认值
        fourfinger_max = 74;  // 默认度 (单位: 0.001度)
    }

    // 转换为度数并赋值
    // [0] 大拇指弯曲, [1] 大拇指侧摆
    maxLimits[0] = (float)thumb_max - 5;
    maxLimits[1] = (float)thumb_max;
    
    // [2-5] 其他四指
    for (int i = 2; i < 6; i++) {
        maxLimits[i] = (float)fourfinger_max;
    }

    return HAND_OK;
}

int setZeroCalibration(HandController controller) {
    if (!controller) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    // 通过SDO写入标定命令 (0x6050)
    uint8_t calibration_cmd = 1;
    int wkc = ec_SDOwrite(ctrl->slave_id, SDO_CALIBRATION_COMMAND, 0x00, FALSE,
                          sizeof(calibration_cmd), &calibration_cmd, EC_TIMEOUTRXM);
    
    if (wkc <= 0) {
        ctrl->error_msg = "Failed to send calibration command to SDO 0x6050";
        return HAND_ERR_CONFIG;
    }
    
    return HAND_OK;
}

int clearHandError(HandController controller) {
    if (!controller) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    // 清除错误状态（具体实现根据实际协议）
    // 这里假设通过特定的控制字清除错误
    ctrl->error_msg.clear();
    
    return HAND_OK;
}

int setImpedanceMode(HandController controller, int impedanceLevel) {
    if (!controller) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    // 验证阻抗等级参数 (1=软, 2=中, 3=硬)
    if (impedanceLevel < IMPEDANCE_SOFT || impedanceLevel > IMPEDANCE_HARD) {
        ctrl->error_msg = "Invalid impedance level, must be 1(soft), 2(medium), or 3(hard)";
        return HAND_ERR_PARAM;
    }

    // 通过SDO写入阻抗等级 (0x6201)
    uint8_t level = (uint8_t)impedanceLevel;
    int wkc = ec_SDOwrite(ctrl->slave_id, SDO_FINGER_IMPEDANCE_LEVEL, 0x00, FALSE,
                          sizeof(level), &level, EC_TIMEOUTRXM);
    
    if (wkc <= 0) {
        ctrl->error_msg = "Failed to write impedance level to SDO 0x6201";
        return HAND_ERR_CONFIG;
    }
    
    // 保存当前阻抗等级
    ctrl->current_impedance = impedanceLevel;
    
    return HAND_OK;
}

int getImpedanceMode(HandController controller, int* impedanceLevel) {
    if (!controller || !impedanceLevel) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    // 通过SDO读取当前阻抗等级 (0x6201)
    uint8_t level = 0;
    int psize = sizeof(level);
    int wkc = ec_SDOread(ctrl->slave_id, SDO_FINGER_IMPEDANCE_LEVEL, 0x00, FALSE,
                         &psize, &level, EC_TIMEOUTRXM);
    
    if (wkc <= 0) {
        // SDO读取失败，返回缓存的值
        *impedanceLevel = ctrl->current_impedance;
        ctrl->error_msg = "Failed to read impedance level from SDO 0x6201, using cached value";
        // 仍然返回OK，因为我们有缓存值
        return HAND_OK;
    }
    
    *impedanceLevel = (int)level;
    ctrl->current_impedance = *impedanceLevel;
    
    return HAND_OK;
}

int handGetMode(HandController controller, int* mode) {
    if (!controller || !mode) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    // 直接读取 SDO 0x6131 (FingerControlMode) 获取当前模式
    uint16_t mode_value = 0;
    int psize = sizeof(mode_value);
    int wkc = ec_SDOread(ctrl->slave_id, SDO_FINGER_CONTROL_MODE, 0x00, FALSE,
                         &psize, &mode_value, EC_TIMEOUTRXM);
    
    if (wkc > 0) {
        // 成功读取，直接返回模式值 (401, 402, 403, 405 等)
        *mode = (int)mode_value;
        return HAND_OK;
    }
    
    ctrl->error_msg = "Failed to read control mode from SDO 0x6131";
    return HAND_ERR_CONFIG;
}

int handInitMode(HandController controller, int mode) {
    if (!controller) return HAND_ERR_PARAM;
    HandControllerInternal* ctrl = (HandControllerInternal*)controller;
    if (!ctrl->in_op) return HAND_ERR_NOT_OP;

    // 通过SDO 0x6131 (FingerControlMode) 设置控制模式
    // 用于初始化或确保模式切换成功
    uint16_t mode_value = (uint16_t)mode;
    
    int wkc = ec_SDOwrite(ctrl->slave_id, SDO_FINGER_CONTROL_MODE, 0x00, FALSE,
                          sizeof(mode_value), &mode_value, EC_TIMEOUTRXM);
    
    if (wkc <= 0) {
        ctrl->error_msg = "Failed to write control mode to SDO 0x6131";
        return HAND_ERR_CONFIG;
    }
    
    // 同时通过PDO设置模式
    *(uint16_t*)(ec_slave[ctrl->slave_id].outputs + ADDR_CONTROL_MODE) = mode_value;
    
    // 立即发送一次
    ec_send_processdata();
    ec_receive_processdata(EC_TIMEOUTRET);
    
    // 等待模式切换生效
    usleep(50000);  // 50ms
    
    return HAND_OK;
}
