# 验证与复现

继承[仓库协作约定](../AGENTS.md)，按[测试矩阵](../docs/development/testing.md)选范围。业务变化先核对[目录契约](../modules/AGENTS.md)，工程工具变化复核[工具说明](../tools/AGENTS.md)。

- 规则与恢复测试给出初始状态、输入序列和可观察的结果。随机用例固定种子，失败时保留最小可复现的操作和样本索引。
- [可移植向量](portable/Vectors.cpp)不依赖图形引擎、设备文件系统和 GoogleTest。更改基准值时说明受影响的规则、协议或随机算法版本，复核旧档及双端兼容性。
- [双人测试](lan/CoopTest.cpp)、[真实 TCP 回环](network/LinkTest.cpp)、模拟器和两台设备分开记录。遇到超时先复核触发、完成和清理条件，不把等待固定帧数当作对端成功。
