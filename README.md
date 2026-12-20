# 咕咕嗷呜拼音 · LangXian IME

适用于 Windows 的小狼毫改版源码。输入全拼、首字母或两者混拼时，先显示本地候选。可选的 Python 代理能异步追加 AI 整句建议。按 Tab 接受建议，原来的数字编号和空格选词目标保持不变。

例如输入 `jintianqubwg` 可以表达「今天去博物馆」。同一串字母可能有多种读法，请在提交前核对人名、数字和否定词。

**这里发布的是开发者源码。** 基于 0.7.11 的公开修订版，未提供经签名的安装程序。没有包含原作者机器上依赖旧版安装记录的迁移程序。构建、测试无需替换当前输入法。

## 首次使用与数据去向

- 新配置默认关闭 AI、续写、活动日志、选词记忆、删字修正学习。旧配置中明确保存的选项会沿用。损坏或不完整的配置不会隐式打开上述选项。
- 启用 AI 并填写自己的 DeepSeek 密钥后，满足触发条件的当前拼音、解码提示和有限的匹配词片段会发送到 DeepSeek。重试可能包含第一轮返回的内容。使用者自行承担 API 费用。没有密钥也能用本地候选。
- AI 设置中的连接测试和命令行验证会主动发出请求。日常离线构建和下方自动化测试无需在线模型。
- 本地设置保存在当前用户的 `.langxian-ime` 目录下。密钥用 Windows DPAPI 保护。仅在本输入法自己的旧版目录查找兼容数据，不扫描其他应用的缓存。
- 主动开启输入日志后，本地可记录输入原文、候选和选词结果。普通选词记忆和删字修正学习分别控制。已声明为密码、私密、禁用或无法确定的范围不启用增强，依赖应用正确声明输入范围。敏感内容请保持离线并关闭日志和学习。
- 提交问题时请用虚构输入复现，勿上传用户目录、日志、API 密钥或配置备份。

## 在本机验证

使用 Windows x64、Python 3.10 或更新版本、Git。设置窗口需要 tkinter。Python 测试依赖 pytest，代理运行使用标准库。

~~~powershell
python -m pip install pytest
python -X utf8 tools/build_lexicon.py --output data/lexicon.tsv data/8105.dict.yaml data/base.dict.yaml --extra data/extra.tsv
python -X utf8 -m pytest tests -q
~~~

## 构建小狼毫分支

需要 Visual Studio 的 MSVC v143、ATL、Windows SDK 10.0.26100.0 和 7-Zip。建议使用短的本地工作路径。若自动定位 Visual Studio 失败，可将环境变量 `LX_VS` 指向含 VC 和 MSBuild 的安装目录。

1. 在干净的工作目录先执行上面的词库构建命令。
2. 运行下面的命令获取官方上游，核对固定提交，应用 `weasel-overlay` 中的修改。该命令拒绝覆盖已有的 `vendor/weasel`。第三方工具、上游自带资源和预编译依赖不提交到本仓库。
3. 准备依赖并构建。原生协议测试不注册或切换输入法。

~~~powershell
python -X utf8 tools/checkout_weasel.py
.\tools\test-weasel-protocol.cmd
python -X utf8 tools/prepare_weasel_build.py
.\vendor\weasel\build-local-boost.cmd
powershell -NoProfile -File vendor/weasel/build-local.ps1 -Platform All
python -X utf8 tools/prepare_weasel_data.py
.\tools\build-weasel-probe.cmd
~~~

使用本地 Git 镜像时，可给 `checkout_weasel.py` 传入已有小狼毫仓库的路径，其下需含固定版本的 librime 和 plum 子模块。脚本读取固定提交，忽略外部工作区的未提交修改。

原生输出位于 `vendor/weasel/output`，预部署方案位于 `build/weasel-data`。集成时将该方案作为运行目录下的 data，保留 langxian-assets/lexicon.tsv，并把 agent 源码和一份 lexicon.tsv 放在服务程序旁。按本机环境配置 agent-runtime.ini 的 [runtime] 节下 python 字段，值为本机 pythonw.exe 绝对路径，INI 使用 UTF-16 LE 带 BOM。安装和系统注册需自行适配。请在测试环境验证后再考虑替换日常输入法。

## 代码和来源

| 路径 | 内容 |
|---|---|
| weasel-overlay | 相对上游小狼毫 0.17.4 修改或新增的完整文件 |
| src/engine、src/tsf、src/weasel | 本地候选、输入范围检查、提交和代理通信 |
| agent | 模型请求、拼音一致性校验、设置和本地记忆 |
| data | 通用词典、示例扩展和 Rime 方案 |
| tests、tools | 合成输入测试和源码构建工具 |

公开版修改了 Python 和原生设置的默认值、旧密钥查找范围、构建目录准备和 Visual Studio 路径检测。源码按 [GPL-3.0](LICENSE) 发布。小狼毫上游为 [rime/weasel 0.17.4](https://github.com/rime/weasel/tree/9cc96e20dc71b80876b12f689bb5863c76c2a7ed)。词典来自 [Rime Ice](https://github.com/iDvel/rime-ice)，保留文件头与 GPL-3.0 许可。librime 1.13.1 保留 BSD 许可。第三方材料保留各自许可，见 [licenses](licenses) 和 [来源及文件清单](docs/sources.json)。
