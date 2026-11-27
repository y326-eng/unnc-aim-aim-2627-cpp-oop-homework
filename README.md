# AIM 2627 C++ OOP Coursework 02

仓库拣货机器人任务分配系统。全部任务规格见 [Problem.pdf](Problem.pdf)，本 README 只负责本地启动。

```bash
cmake -S . -B build
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
./build/debug_task
```

## 修改范围

- 可以修改：`include/`、`src/`、`README.md`、`docs/`。
- 不要修改：`tests/`、`tools/`、`.github/`、`CMakeLists.txt`、`Problem.pdf`。
- `src/debug/main.cpp` 是 Q4 的独立调试任务；不要通过绕开缺陷的输出方式得分。

## ROS 2 演示

ROS 2 部分在 `ros2_ws/` 中独立构建，复用 `include/` 和 `src/` 的核心实现。课程使用 ROS 2 Jazzy，演示不依赖硬件。命令见题面 Q2。

## 文档交付

在 `docs/README.md` 和 `docs/DESIGN.md` 中完成 Q5。初始文件只是提示骨架，正式要求以题面为准。

## Agent 会话归档

允许并鼓励合理使用 AI 辅助开发，但必须保留可核对的过程记录。参照 Python CW 与 C++ Assessment 01，本作业使用 Agent Session Commit（AgentLedger）v0.1.5。

在个人学生仓库根目录配置，不要在教师完整目录或其他项目中安装：

```bash
python -m venv .venv-agent-session-commit
source .venv-agent-session-commit/bin/activate
python -m pip install --index-url https://pypi.org/simple 'agent-session-commit[pre-commit]==0.1.5'
agent-session-commit install --pre-commit
agent-session-commit status
```

每次正常 `git commit` 后，post-commit hook 会把新增 AI 会话打包到 `.agent-sessions/bundles/` 并 amend 到同一提交。`.agent-sessions/bundles/` 必须提交；`.agent-sessions/source/` 与 `.venv-agent-session-commit/` 已忽略。没有使用 AI 时，在 README 末尾明确声明并提供开发记录。

提交前检查：

```bash
git rev-parse HEAD
git show --stat HEAD -- .agent-sessions/
```

## AI 使用与开发过程

本项目使用了 AI 辅助开发，记录如下。

- 工具与模型：ZCode（deepseek/deepseek-flash）。
- 使用日期：2026-11-27。
- 帮助范围：
  - 分析题面与仓库现状，制定 Q1 → Q4 → Q3 → Q2 → Q5 的完成顺序；
  - Q1 核心库实现：`Inventory`、`audit::Trace`、`priority` / `stock` 策略、`Scheduler`、输入规范化；
  - Q4 `LegacyDispatcher::submit` 的事务一致性修复；
  - Q3 / Q2 的结构审计、ROS 2 构建与运行验证；
  - Q5 文档整理与命令、输出核对。
- 未采用的建议：
  - 不修改 `ros2_ws/`（不在允许修改路径内，且现有节点实现已完整）；
  - 不修改 `tests/`、`tools/`、`.github/`、根 `CMakeLists.txt`、`Problem.pdf`；
  - 不为通过演示硬编码六条输出；
  - 不引入 C++ 标准库以外的第三方依赖。
- 验证方式：
  - `tools/check.sh`、`./build/public_tests`（2/2）、`./build/core_demo`、`./build/debug_task`（`S1 no 5 yes 0`）；
  - `python3 tools/validate_structure.py`（`Structure OK`）；
  - 额外使用 ASan/UBSan 编译的边界驱动程序检查 Q1 核心库与 Q4 调试程序；
  - 清空 `ros2_ws/{build,install,log}` 后执行 `colcon build --symlink-install`，连续 3 次 `ros2 launch` 核对六条输出、自动退出与无残留进程；
  - 使用完成端点发现后再发送事件的订阅器核对 `/dispatch_results` 的完整六条消息；
  - 检查 `git status` 与受保护路径，确认改动范围符合提交要求。

归档位置：AgentLedger v0.1.5 的归档位于 `.agent-sessions/bundles/`。Q1、Q4 的提交早于 AgentLedger 安装，因此这两个提交本身不含 bundle；安装后的 Q5 文档提交包含覆盖完整开发会话的归档。可用以下命令核对：

```bash
agent-session-commit status
git show --stat HEAD -- .agent-sessions/
```

所有 AI 生成的代码与文档均已逐项复核并通过上述命令验证；提交者需能够现场解释提交内容。
