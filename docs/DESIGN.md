# Design and debugging record

本文档记录核心库的职责划分、策略差异、状态规则，以及 Q4 调试程序的事务一致性缺陷分析与验证记录。

## Class responsibilities

### 核心类型

| 类型 / 模块 | 职责 | 不负责 |
|---|---|---|
| `warehouse::Order` | 表示单张订单：订单 ID、SKU、数量；一张订单只有一种 SKU | 不理解调度策略 |
| `warehouse::PickStation` | 表示单个拣货站：站点 ID、可用库存、机器人状态、当前订单 ID | 不执行派单决策 |
| `warehouse::Inventory` | 管理站点集合：注册、按 ID 查询、列出站点、筛选候选站、原子扣减并占用机器人、校验并完成任务 | 不选择策略，不知道该站被哪个策略选中 |
| `dispatch::DispatchPolicy` | 抽象策略接口：只接收已筛选的候选站，返回选中的站点 ID | 不持有库存，不修改机器人状态 |
| `dispatch::Scheduler` | 协调“校验订单 → 筛选候选 → 策略选择 → 原子 reserve → 写 Trace”以及“按站点 + 订单精确完成” | 不实现具体策略，不直接操作站点私有字段 |
| `audit::Trace` | 按发生顺序保存成功的派单/完成事件 | 不校验订单，不调用调度器 |
| `app` 输入函数 | `normalize_sku` 去除首尾空白并大写；`valid_station_id` / `valid_order_id` 拒绝空串和首尾空白 | 不实现库存扣减或状态转换 |

`Inventory` 的唯一私有存储是 `std::map<std::string, PickStation>`。外部只能通过 `station()`、`stations()` 获得站点副本，通过 `available_for()`、`reserve()`、`finish()` 完成受控操作，无法绕过 `Inventory` 直接修改库存或机器人状态。

## Namespace boundaries

| 命名空间 | 主要文件 | 允许依赖 | 禁止依赖 |
|---|---|---|---|
| `warehouse` | `include/warehouse/domain.hpp`、`src/warehouse/domain.cpp` | C++ 标准库 | `dispatch/`、`audit/`、`app/`、ROS |
| `dispatch` | `include/dispatch/policy.hpp`、`include/dispatch/scheduler.hpp` 及对应 `.cpp` | `warehouse`、`audit`、C++ 标准库 | `app/`、ROS；不暴露 `Inventory` 内部容器 |
| `audit` | `include/audit/trace.hpp`、`src/audit/trace.cpp` | C++ 标准库 | 其他项目内命名空间、ROS |
| `app` | `include/app/cli.hpp`、`include/app/application.hpp`、`include/app/contracts.hpp`、`src/app/cli.cpp`、`src/app/main.cpp` | 核心库公开接口、C++ 标准库 | 不实现库存扣减/状态转换规则 |

单向依赖关系：

```
app ──> dispatch ──> warehouse
                  └─> audit
warehouse、audit ──> C++ 标准库
```

- `warehouse/domain.hpp` 只包含 `<map>`、`<optional>`、`<string>`、`<vector>`，没有项目内头文件，也没有 `rclcpp` / `std_msgs`。
- `audit/trace.hpp` 只包含 `<string>`、`<vector>`。
- `dispatch/scheduler.hpp` 依赖 `dispatch/policy.hpp`、`audit/trace.hpp`、`warehouse/domain.hpp`，方向始终向下。
- ROS 包通过 `warehouse_core` 目标编译同一组 `src/warehouse/domain.cpp`、`src/dispatch/policy.cpp`、`src/dispatch/scheduler.cpp`、`src/audit/trace.cpp`、`src/app/cli.cpp`，dispatcher 节点只调用 `Scheduler::submit` / `Scheduler::complete`，没有复制库存扣减或候选筛选逻辑。

## Strategy choice

两种策略都继承 `dispatch::DispatchPolicy`，输入均为已按站点 ID 字典序升序排列的合格候选站，可在不修改 `Scheduler` 的前提下通过 `make_policy(name)` 切换。

| 策略 | 选择规则 |
|---|---|
| `priority` | 直接选择候选列表的第一个站点，即站点 ID 字典序最小的合格候选站 |
| `stock` | 选择当前库存最多的候选站；库存并列最多时选择站点 ID 字典序较小的站点 |

`StockPolicy::select` 显式比较 `(stock, station id)`，因此即使调用方传入的候选顺序不是按 ID 排序，平局规则仍然成立。

### 同一初始状态下的不同选择

初始状态：`S1` 库存 1、`S2` 库存 3，两台机器人均 idle；订单 `O1 / SKU-A / 数量 1`。

候选站（按站点 ID 排序）：`S1(1)`、`S2(3)`。

- `priority` 选择候选首项 → `S1`
- `stock` 选择库存最多的站点 → `S2`

实际运行一个临时驱动程序（链接当前核心库）输出：

```
candidates: S1(1) S2(3)
priority=S1
stock=S2
```

## State transitions

| 操作 | 库存 | 机器人状态 | 当前订单 ID | 审计轨迹 |
|---|---|---|---|---|
| 派单成功 | 选中站点库存减少订单数量，结果 ≥ 0 | 选中站点由 `idle` 变为 `busy` | 选中站点记录该订单 ID | 追加 `DISPATCH <order_id> <station_id>` |
| 派单失败（非法数量/非法 ID/无候选站等） | 所有站点不变 | 所有站点不变 | 所有站点不变 | 不追加任何记录 |
| 完成成功 | 目标站点库存不变（货物已拣出，不恢复） | 目标站点由 `busy` 变为 `idle` | 目标站点清空当前订单 ID | 追加 `COMPLETE <order_id> <station_id>` |
| 重复完成 / 错误订单完成 / 错误站点完成 | 所有站点不变 | 所有站点不变 | 所有站点不变 | 不追加任何记录 |

实现顺序保证原子性：`Inventory::reserve` 和 `Inventory::finish` 都先完成全部合法性校验，再修改状态；任何失败分支都在修改前返回。全局不变量是任意站点库存 ≥ 0，且同一台机器人同一时刻最多执行一张订单。

## Debugging evidence

### 复现输入

Q4 的固定场景：

1. 初始库存 `S1=3`、`S2=5`，两台机器人均 idle。
2. 提交 `O1`（数量 2）。
3. 提交 `O2`（数量 6）。
4. 完成 `O1`。
5. 提交 `O3`（数量 1）。

运行命令：

```bash
./build/debug_task
```

### 修复前输出

```
S1 no -1 yes 0
```

用初始提交中的原始实现复现：

```bash
git show 32da213:src/debug/main.cpp > /tmp/debug_original.cpp
g++ -std=c++17 -Wall -Wextra -Wpedantic /tmp/debug_original.cpp -o /tmp/debug_original
/tmp/debug_original
# S1 no -1 yes 0
```

第二个字段为 `no` 表示 O2 被拒绝；第三个字段为 `-1` 说明拒绝路径错误地修改了 S2 的库存。

### 根因

`LegacyDispatcher::submit` 在检查库存之前就执行了扣减：

```cpp
if (!busy_[station_id]) {
    item.second -= quantity;
    if (item.second < 0) {
        return {false, "", "insufficient stock"};
    }
    busy_[station_id] = true;
    orders_[station_id] = order_id;
    return {true, station_id, "accepted"};
}
```

处理 O2（数量 6）时，S1 为 busy 被跳过，S2 库存 5 被先扣成 -1，然后才返回失败。失败派单因此产生了副作用，违反了“失败无副作用”和“库存 ≥ 0”的不变量。

### 修复

把校验全部前移，只有所有条件满足后才扣库存和更新状态：

```cpp
Decision submit(const std::string& order_id, int quantity) {
    if (quantity <= 0) {
        return {false, "", "invalid quantity"};
    }
    for (auto& item : stock_) {
        const std::string& station_id = item.first;
        if (busy_[station_id]) {
            continue;
        }
        if (item.second < quantity) {
            return {false, "", "insufficient stock"};
        }
        item.second -= quantity;
        busy_[station_id] = true;
        orders_[station_id] = order_id;
        return {true, station_id, "accepted"};
    }
    return {false, "", "no available station"};
}
```

保留原有控制流：仍按站点 ID 顺序扫描；遇到第一个空闲站点时，如果库存不足立即拒绝，不继续扫描后续站点。类结构、公开方法签名和五个输出字段的格式均未改变，也没有硬编码输出。

### 修复后输出

```
S1 no 5 yes 0
```

### 历史记录

- 初始版本（含缺陷）：提交 `32da213`
- 修复版本：提交 `565e614 complete q4`
- 修复前的实现可通过 `git show 32da213:src/debug/main.cpp` 查看。

## Boundary verification records

以下记录使用一个临时驱动程序完成：该程序通过 `#define main ...` 复用 `src/debug/main.cpp` 中的 `LegacyDispatcher` 类，不修改仓库内的正式场景。实际输出如下（均为原样文本）：

| # | 场景 | 输入 | 预期 | 实际运行结果 |
|---:|---|---|---|---|
| 1 | 库存不足 | `S1=1, S2=5`，提交 `O1` 数量 2 | 拒绝，所有站点库存/状态不变，无负库存 | `insufficient: accepted=no reason=insufficient stock S1=1 S2=5 busyS1=no busyS2=no` |
| 2 | 库存恰好等于数量 | `S1=4`，提交 `O1` 数量 4 | 接受 S1，库存变为 0，S1 busy | `exact: accepted=yes station=S1 S1=0 busyS1=yes` |
| 3 | 忙碌站点被跳过 | `S1=3, S2=2`；先提交 `O1` 数量 1，再提交 `O2` 数量 2 | O1→S1，O2→S2；S1=2、S2=0，两站均 busy | `busy-skip: O1=S1 O2=S2 S1=2 S2=0 busyS1=yes busyS2=yes` |
| 4 | 第一个空闲站库存不足不扫描后续站 | `S1=1, S2=5, S3=5`，提交 `O1` 数量 2 | 立即拒绝；S2、S3 库存和状态不变 | `first-idle-insufficient: accepted=no reason=insufficient stock S1=1 S2=5 S3=5 busyS1=no busyS2=no busyS3=no` |
| 5 | 非法数量 | `S1=3, S2=5`，提交数量 0 | 拒绝；库存和 busy 状态不变 | `invalid-quantity: accepted=no reason=invalid quantity S1=3 S2=5 busyS1=no busyS2=no` |
| 6 | 重复完成 | `S1=3`，提交 `O1` 数量 1，连续完成两次 | 第一次成功，第二次拒绝；S1=2，最终 idle | `repeat-complete: submit=yes first=yes second=no S1=2 busyS1=no` |

原始输出汇总：

```
official: S1 no 5 yes 0
insufficient: accepted=no reason=insufficient stock S1=1 S2=5 busyS1=no busyS2=no
exact: accepted=yes station=S1 S1=0 busyS1=yes
busy-skip: O1=S1 O2=S2 S1=2 S2=0 busyS1=yes busyS2=yes
first-idle-insufficient: accepted=no reason=insufficient stock S1=1 S2=5 S3=5 busyS1=no busyS2=no busyS3=no
invalid-quantity: accepted=no reason=invalid quantity S1=3 S2=5 busyS1=no busyS2=no
repeat-complete: submit=yes first=yes second=no S1=2 busyS1=no
```

以上结果确认：失败派单不再修改库存、忙碌状态或当前订单；库存恰好等于数量可以成功；忙碌站点会被跳过；重复完成不会产生额外副作用。
