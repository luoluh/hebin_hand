# EC Hand 触觉对比实验 — CSV 数据分析方案

> **SDK**: `libhand_controller.so` V2.3.0 (EtherCAT SOEM, SM 同步模式)
> **数据来源**: 合滨智能灵巧手 `hand_controller.h` API 直接读取
> **参考文档**: `灵巧手SDK_API手册_V2.3.0.pdf` — 第 7/8/12 节 / 附录 A

---

## 1. CSV 列定义与数据源

### 1.1 元数据列

| 列名 | 来源 | 意义 |
|------|------|------|
| `timestamp` | 系统时间 (`datetime.now`) | 数据记录时刻，精度 ms |
| `hand_name` | 用户配置 | 手标识: `hand_touch` / `hand_notouch` |
| `control_mode` | 当前控制模式 | `"position"` = 无触觉 Baseline / `"impedance"` = 有触觉 Touch |
| `experiment` | 实验类型 | `"press"` = 按压 / `"grasp"` = 抓取 |
| `trial` | 轮次计数器 | 第 N 次重复 |
| `phase` | 动作阶段 | `grasp_open` / `grasp_close` / `grasp_hold_Ns` / `grasp_release` |
| `object_type` | 物体类型 | `"button"` / `"rigid"` / `"compliant"` |

### 1.2 关节位置 (API 手册 §6 / 附录 A)

| 列名 | SDK 函数 | 编码 | 单位 | 范围 |
|------|----------|------|------|------|
| `target_pos_0~5` | 用户设定 | — | 度 (°) | [0] 拇指弯 0~60, [1~4] 四指 0~75, [5] 拇指侧摆 0~60 |
| `actual_pos_0~5` | `handGetPositions()` | int32 *÷1000* | 度 (°) | 同目标位 |

> **来源**: TxPDO 偏移 0/12/24/36/48/60, int32, ÷1000→度 (手册 §12.2)
>
> **意义**: actual_pos 与 target_pos 的差值反映手是否准确到达目标。差值大 = 被物体挡住了。
>
> **可比较值**:
> - **Baseline vs Touch 同体位差**: Touch 在阻抗模式下接触物体后自动停住，位差更大；Baseline 位置模式用力推到位，位差更小但力更大
> - **开合度**: actual_pos 最大值减最小值反映手张开程度。刚性物体开合度小、柔性物体开合度大

### 1.3 关节速度 (API 手册 §8.1 / 附录 A)

| 列名 | SDK 函数 | 编码 | 单位 |
|------|----------|------|------|
| `velocity_0~5` | `handGetVelocities()` | int32 *÷1000* | 度/秒 |

> **来源**: TxPDO 偏移 4/16/28/40/52/64, int32, ÷1000→度/秒 (手册 §12.2)
>
> **意义**: 反映手指运动快慢。被物体挡住时速度趋近 0。
>
> **可比较值**:
> - **Touch 闭合阶段**: 接触物体后速度突变为 0 (阻抗模式自动停住)
> - **Baseline 闭合阶段**: 接触物体后仍在推，速度非零（PID 强行跟踪目标）
> - 保持阶段速度应为 0

### 1.4 接触力 (API 手册 §7.2 / 附录 A) — **核心触觉指标**

| 列名 | SDK 函数 | 编码 | 单位 | 范围 |
|------|----------|------|------|------|
| `force_0~4` | `handGetForces()` | int16 *÷10* | N (牛顿) | 值域取决于固件 |

> **来源**: TxPDO 偏移 8/20/32/44/56, int16, ÷10→N (手册 §12.2)
>
> **⚠ 标定说明**: 手册称单位为 N (÷10)，但实验实测值为 ~400 量级（物理上 ~40kg 不合理），可能固件 PDO 偏移有差异。因此**重点关注相对比较**而非绝对值。
>
> **意义**: 手指与物体接触时的力反馈。力越大 = 夹持越紧 = 也可能损害物体。
>
> **关键比较**:
> | 对比项 | 预期 Touch | 预期 Baseline | 分析结论 |
> |--------|-----------|-------------|---------|
> | 闭合阶段 max force | **低** (阻抗屈服) | **高** (位置硬推) | Touch 更柔和 |
> | 保持阶段 force | **稳定中低** | **持续高** | Touch 不伤人/物 |
> | 柔性物体 force | **更低** (SOFT 阻抗) | **最高** (无视阻力) | Touch 保护柔性物 |

### 1.5 电机电流 (API 手册 §8.2 / 附录 A)

| 列名 | SDK 函数 | 编码 | 单位 |
|------|----------|------|------|
| `current_0~4` | `handGetCurrents()` | int16 *÷10* | A (安培) |

> **来源**: TxPDO 偏移 10/22/34/46/58, int16, ÷10→A (手册 §12.2)
>
> **意义**: 电流反映电机出力。堵转或高负载时电流飙升 → 发热 → 寿命损耗。
>
> **可比较值**:
> | 对比 | 预期 | 分析 |
> |------|------|------|
> | 闭合阶段平均电流 | Touch < Baseline | Touch 不堵转，电流低 |
> | 保持阶段电流趋势 | Touch 平缓 / Baseline 持续高 | Touch 省电、延长电机寿命 |
> | 电流 × 保持时间 | 积分值: Touch < Baseline | 定量比较"寿命损耗" |

### 1.6 控制输出与状态

| 列名 | 来源 | 意义 |
|------|------|------|
| `impedance_level` | `setImpedanceMode()` 的设定值 | 1=软 / 2=中 / 3=硬 (仅 Touch 模式) |
| `wkc` | `handProcess()` 返回值 | Working Counter, 正常=2, 异常<2 |
| `max_force_N` | max(handGetForces()) | 本次 snapshot 的最大力 (简化分析) |
| `force_guard_action` | 动作标记 | `open_position` / `close_impedance` / `holding` 等 |

---

## 2. 五种评估方案与对应分析

### ① 损耗度 — 物体是否被夹坏

**可对比数据**: `force_0~4` + `actual_pos_0~5`

| 分析方法 | 公式 |
|----------|------|
| 最大夹持力 | `max(force[0~4])` during `grasp_close` + `grasp_hold` |
| 过夹判断 | `actual_pos` vs `target_pos` — 若 actual ≈ target 且 force 很高 → 已夹死 |
| 柔性物评估 | 重点查 `grasp_compliant` + `phase=grasp_close` 的 force 值 |

**Touch vs Baseline 预期**: Touch 力更低 → 损耗更小

### ② 寿命推测 (电机磨损)

**可对比数据**: `current_0~4` + 时间

| 分析方法 | 公式 |
|----------|------|
| 平均电流 | `avg(current[0~4])` per phase |
| 累计电量 | `∑(current × Δt)` 保持阶段积分 |
| 堵转时间 | `count(force > 阈值 AND velocity ≈ 0)` |

> **来源**: 电机寿命与电流正相关 (I²R 发热)，长时间堵转加速碳刷/轴承磨损

**Touch vs Baseline 预期**: Touch 不堵转 → 电流低 → 寿命更长

### ③ 抓握开合度 — 对不同尺寸物体的适应性

**可对比数据**: `actual_pos_0~5` across different `object_type`

| 分析方法 | 公式 |
|----------|------|
| 开合量 | `sum(actual_pos[i])` for bending joints [0~4] |
| 自适应度 | `Δ开合量 = 空载开合量 − 有载开合量` (越大说明越自适应) |
| 过度闭合 | `actual_pos > 物体尺寸对应角度` → 夹空/夹坏 |

> 原理: 阻抗模式下，物体越大手指停得越早 (开合量小)；物体越小手指闭合越多 (开合量大)。位置模式不论物体大小都推到同一位置。

**Touch vs Baseline 预期**: Touch 开合度随物体大小自动变化 → 泛化性强

### ④ 抓取稳定性 — 是否滑落

**可对比数据**: `actual_pos_0~5` + `force_0~4` during `grasp_hold`

| 分析方法 | 公式 |
|----------|------|
| 位置漂移 | `|actual_pos(t) − actual_pos(t−Δt)|` > 3° → 可能滑落 |
| 力衰减 | `force(t) < force(t=0) × 0.7` → 可能滑落 |
| 保持稳定性 | 保持阶段位置标准差 < 2° 为稳定 |

**Touch vs Baseline 预期**: Touch 适应性好稳定性高；Baseline 可能把硬物弹飞、夹碎软物

### ⑤ 泛化能力 — 换物体不调参

**可对比数据**: 多组 trial 间的 `force` + `actual_pos` 一致性

| 分析方法 | 公式 |
|----------|------|
| 力变异系数 | `CV = σ(force) / μ(force)` across trials — 越小越稳定 |
| 位姿变异系数 | `CV = σ(actual_pos) / μ(actual_pos)` — 越小越一致 |

> 原理: 好的控制策略在不同物体上应表现出相似的力/位置特征，不需要针对每个物体调参

**Touch vs Baseline 预期**: Touch CV 更小 (阻抗自适应性)，Baseline CV 更大 (无视物体)

---

## 3. 快速分析表 — 按实验阶段读 CSV

### 按压实验 (experiment=press)

| phase | 关注数据 | 分析问题 |
|-------|---------|---------|
| `press_ready` | actual_pos | 预备姿势是否一致 |
| `press_down` | max_force, actual_pos | 按压力有多大？位置到了吗？ |
| `press_release` | actual_pos | 是否回到预备位置 |

### 抓取实验 (experiment=grasp)

| phase | 关注数据 | 分析问题 |
|-------|---------|---------|
| `grasp_open` | actual_pos | 是否完全张开？张开姿势一致吗？ |
| `grasp_close` | **force**, **actual_pos**, **current** | 接触力多大？停在哪？电流多高？ |
| `grasp_hold_*s` | **force trend**, **current trend** | 力是否稳定？电流持续水平？ |
| `grasp_release` | actual_pos | 能否回到张开位置 |

---

## 4. 一行命令分析

```bash
# 统计两种模式的 max force 对比
python3 -c "
import csv
data = {p: [] for p in ['position', 'impedance']}
for row in csv.DictReader(open('logs/ec_experiment_xxx.csv')):
    m = row['control_mode']
    if m in data and row['max_force_N']:
        data[m].append(float(row['max_force_N']))
for m, v in data.items():
    if v: print(f'{m}: max={max(v):.0f} min={min(v):.0f} avg={sum(v)/len(v):.0f}')
"
```

---

## 5. 数据溯源总结

| CSV 列 | SDK API 函数 | 手册章节 | TxPDO 偏移 | 原始类型 | 解码 |
|--------|-------------|---------|-----------|---------|------|
| actual_pos | `handGetPositions()` | §6.2 / §12.2 | 0/12/24/36/48/60 | int32 | ÷1000 |
| velocity | `handGetVelocities()` | §8.1 / §12.2 | 4/16/28/40/52/64 | int32 | ÷1000 |
| force | `handGetForces()` | §7.2 / §12.2 | 8/20/32/44/56 | int16 | ÷10 |
| current | `handGetCurrents()` | §8.2 / §12.2 | 10/22/34/46/58 | int16 | ÷10 |
| wkc | `handProcess()` | §10 / §13.4 | 通信诊断 | int | — |
