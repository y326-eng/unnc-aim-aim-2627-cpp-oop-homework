# Operation and verification

本文档面向第一次接手该仓库的维护者。除特别说明外，所有命令都从仓库根目录开始执行，可直接复制运行。

实测环境：Ubuntu 24.04.5 LTS、g++ 13.3.0、CMake 3.28.3、ROS 2 Jazzy。

## Build

### 配置、构建与运行测试

```bash
cmake -S . -B build
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
```

预期末尾输出：

```
100% tests passed, 0 tests failed out of 2
```

### 单独运行各目标

```bash
./build/public_tests
# 预期：PUBLIC 2/2

./build/core_demo
# 预期：AIM OOP CW2 1.0，退出码 0

python3 tools/validate_structure.py
# 预期：Structure OK
```

### 一键检查

```bash
tools/check.sh
```

### 从干净构建目录复现

```bash
rm -rf build
cmake -S . -B build
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
./build/public_tests
./build/core_demo
./build/debug_task
python3 tools/validate_structure.py
```

## Debug output

Q4 的独立调试程序是 `src/debug/main.cpp`，不链接 `aim_oop_core`。运行：

```bash
./build/debug_task
```

- 修复前（初始提交 `32da213` 中的版本）：`S1 no -1 yes 0`
- 修复后（当前版本）：`S1 no 5 yes 0`

五个字段依次为：

| 字段 | 含义 | 修复前 | 修复后 |
|---|---:|---:|---:|
| 1 | O1（数量 2）成功派单后的站点 ID | S1 | S1 |
| 2 | O2（数量 6）是否被接受 | no | no |
| 3 | O2 被拒后 S2 的库存 | -1 | 5 |
| 4 | 完成 O1 后 O3（数量 1）是否被接受 | yes | yes |
| 5 | O3 被接受后 S1 的最终库存 | 0 | 0 |

复现修复前版本：

```bash
git show 32da213:src/debug/main.cpp > /tmp/debug_original.cpp
g++ -std=c++17 -Wall -Wextra -Wpedantic /tmp/debug_original.cpp -o /tmp/debug_original
/tmp/debug_original
# 预期：S1 no -1 yes 0
```

## ROS 2 demo

ROS 2 部分位于 `ros2_ws/`，复用仓库根目录 `include/` 与 `src/` 的核心实现。

### 构建

```bash
source /opt/ros/jazzy/setup.bash
cd ros2_ws
colcon build --symlink-install
source install/setup.bash
```

预期：`Summary: 1 package finished`，无编译错误。

### 运行

```bash
ros2 launch warehouse_dispatch warehouse_demo.launch.py
```

预期终端按顺序出现六条核心输出（行首可能带有 `[INFO] ... [warehouse_dispatcher]:` 前缀）：

```
ACCEPT O1 S1
ACCEPT O2 S2
REJECT O3
COMPLETE O1
REJECT O4
WAITED 1
```

随后 `warehouse_simulator` 与 `warehouse_dispatcher` 都自动退出，`ros2 launch` 返回命令提示符。核对无残留节点：

```bash
ros2 node list        # 应为空
pgrep -x dispatcher   # 无输出
pgrep -x simulator    # 无输出
```

话题类型：

```
/warehouse_events   std_msgs/msg/String
/dispatch_results   std_msgs/msg/String
```

### 从干净 ROS 工作区重建

```bash
cd ros2_ws
rm -rf build install log
source /opt/ros/jazzy/setup.bash
colcon build --symlink-install
source install/setup.bash
ros2 launch warehouse_dispatch warehouse_demo.launch.py
```

## ROS 2 预期输出对照

| 输入事件（`/warehouse_events`） | 调度逻辑 | 预期输出（`/dispatch_results`） | 状态变化 |
|---|---|---|---|
| `ORDER O1 SKU-A 1` | S1(3)、S2(2) 均合格；priority 选字典序最小的 S1 | `ACCEPT O1 S1` | S1：库存 3→2，busy，订单 O1；S2 不变 |
| `ORDER O2 SKU-A 1` | S1 为 busy 被排除；仅 S2(2) 合格 | `ACCEPT O2 S2` | S2：库存 2→1，busy，订单 O2；S1 不变 |
| `ORDER O3 SKU-A 2` | S1、S2 均为 busy，候选为空 | `REJECT O3` | 无变化 |
| `COMPLETE O1` | 匹配到 busy 且持有 O1 的 S1 | `COMPLETE O1` | S1：busy→idle，清空订单；库存保持 2 |
| `ORDER O4 SKU-A 3` | S1 库存 2 < 3，S2 为 busy，候选为空 | `REJECT O4` | 无变化 |
| `WAIT 1` | 收到等待控制指令，不修改仓库状态 | `WAITED 1` | 无变化；随后两节点自动退出 |

## Failure notes

1. **`ros2: command not found` 或 `colcon: command not found`**
   - 原因：未加载 ROS 2 环境，或未安装 ROS 2 Jazzy。
   - 排查：`echo $ROS_DISTRO` 应为 `jazzy`；`which colcon` 应有输出。
   - 处理：执行 `source /opt/ros/jazzy/setup.bash`；若仍找不到，安装 ROS 2 Jazzy 后重试。

2. **`colcon build` 找不到核心库头文件或源文件**
   - 原因：没有在 `ros2_ws` 目录构建，或 `CORE_SOURCE_DIR` 相对路径失效。
   - 排查：`pwd` 应为仓库下的 `ros2_ws`；确认仓库根目录存在 `include/` 与 `src/`；查看 `ros2_ws/src/warehouse_dispatch/CMakeLists.txt` 中 `CORE_SOURCE_DIR` 是否为 `${CMAKE_CURRENT_SOURCE_DIR}/../../..`。
   - 处理：`cd ros2_ws && rm -rf build install log && colcon build --symlink-install`。

3. **launch 后没有出现六条输出，或进程不退出**
   - 排查：另开终端执行 `ros2 node list`、`ros2 topic list -t`、`ros2 topic echo /dispatch_results`，确认 `/warehouse_events` 有 simulator 发布。
   - 处理：`Ctrl-C` 结束 launch；`pkill -f warehouse_dispatch` 清理残留节点后重新 launch。
   - 注意：外部订阅器启动过晚时可能错过前几条消息（DDS 端点发现时序），这不代表调度器少发；建议先启动订阅器并确认端点匹配，再核对 `/dispatch_results`。

4. **`python3 tools/validate_structure.py` 报错**
   - 按输出逐项检查：必需文件是否存在、头文件 include guard 是否完整、是否存在 `using namespace`、`warehouse/domain.hpp` 是否反向包含 `dispatch/` 或 ROS、ROS CMake 是否仍编译共享核心源码。

5. **`./build/public_tests` 失败**
   - 查看第一条 `FAIL:`；确认已重新执行 `cmake --build build`；不要修改 `tests/`，应修复 `include/` 或 `src/` 中的实现。
