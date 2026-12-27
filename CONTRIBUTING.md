# 参与 MilkTower

Owner 的工作方式见 [AGENTS.md](AGENTS.md)。外部贡献者通过工作分支提交 Pull Request。

1. 从[文档导航](docs/index.md)找到相关设计。反馈问题请给出可复现步骤或相互矛盾的具体条款，说明预期和实际观察。提交日志前移除个人信息。
2. 一次提交围绕一个可以单独审查的变化。说明受影响的模块、平台和版本。涉及规则或协议时，列出旧存档与旧客户端的处理方式。
3. 按[规范](docs/development/cpp.md)和[验证范围](docs/development/testing.md)检查，使用[PR 模板](.github/pull_request_template.md)。文档修改须检查链接、模型和相关案例。
4. 新增图片、字体或音频需说明来源、许可与分发范围。未获分发授权的素材不入库。

无头核心的构建和测试命令见[构建说明](docs/development/build.md)。无头测试与双端客户端验收分开报告。
