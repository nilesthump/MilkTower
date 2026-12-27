# 工程工具

继承[仓库协作约定](../AGENTS.md)。先读[构建说明](../docs/development/build.md)、[模块边界](../docs/components.md)和[发布约定](../docs/releases/README.md)。变更阈值时对照[规模审查](../docs/development/cpp.md)，变更依赖方向时同步[目标清单](../docs/contracts/modules.json)和关联图源。

- 从仓库根目录按构建说明安装固定版本的审查依赖，再运行 `python -B -m unittest discover -s tests/tools`。
- 检查 `python tools/milk.py check` 及受影响平台的构建命令。报告分别保留目标、源码和可选的 CMake 配置证据。缺失数据时明确指出范围。
- `--dry-run` 和 `impact` 只输出计划。CI 调试包与正式发版分别管理，生成编号或归档不会授权创建标签或对外发布。
