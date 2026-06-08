# llm_qwen — 千问 Qwen3.5-2B 本地 MFC 对话程序

基于 **MFC 对话框** 的 Windows 桌面应用，通过 **llama.cpp** 在本地加载并运行 **Qwen3.5-2B**（GGUF 格式）模型。

上游模型：[ModelScope — Qwen/Qwen3.5-2B](https://www.modelscope.cn/models/Qwen/Qwen3.5-2B)

## 功能

| 控件 | 说明 |
|------|------|
| **输入编辑框** | 多行文本，接受用户提问 |
| **输出编辑框** | 只读，显示模型回复（流式追加） |
| **确定** | 在后台线程启动推理，不阻塞界面 |
| **清屏** | 同时清空输入与输出编辑框 |

## 环境要求

- Windows 10/11 x64
- **Visual Studio 2026**（或 2022），需安装：
  - 「使用 C++ 的桌面开发」
  - **MFC 和 ATL 支持**
- **CMake**、**Git**、**Python 3**（仅首次运行 `scripts\setup.ps1` 时需要）

## 使用方式

### 依赖与模型（通常已完成）

工程目录下应已有：

- `models\Qwen3.5-2B.Q4_K_M.gguf`（约 1.27 GB）
- `third_party\lib\x64\Release\llama.lib`
- `third_party\bin\x64\Release\llama.dll` 及 `ggml*.dll`

若缺失，在项目根目录执行一次：

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\setup.ps1
```

`setup.ps1` 会：

1. 编译 llama.cpp（`llama.dll` / `llama.lib`）
2. 从 ModelScope 下载 `diodel/Qwen3.5-2B-Q4_K_M-GGUF`（由 [Qwen/Qwen3.5-2B](https://www.modelscope.cn/models/Qwen/Qwen3.5-2B) 量化而来）
3. 复制为 `models\Qwen3.5-2B.Q4_K_M.gguf`

> ModelScope 上 `Qwen/Qwen3.5-2B` 为 Safetensors 原始权重；llama.cpp 需要 GGUF，因此默认下载其社区量化版本。若需从原始权重本地转换，可加参数 `-ConvertFromSource`。

### 编译与运行

1. 打开 `llm_qwen.sln`
2. 选择 **Release | x64**
3. 生成解决方案（F7）
4. 运行 `bin\x64\Release\llm_qwen.exe`

首次点击「确定」会加载模型（约数十秒），之后即可对话。

## 项目结构

```
llm_qwen/
├── llm_qwen.sln
├── llm_qwen/              # MFC 源码
├── models/                # GGUF 模型
├── scripts/setup.ps1      # 依赖与模型准备脚本
└── third_party/           # llama.cpp 及编译产物
```

## 常见问题

**找不到 llama.h / llama.lib**

运行 `scripts\setup.ps1` 编译 llama.cpp。

**找不到模型文件**

确认 `models\Qwen3.5-2B.Q4_K_M.gguf` 存在；Release 编译后会自动复制到 `bin\x64\Release\models\`。

**平台工具集错误**

工程默认使用 **v145**（VS 2026）。若使用 VS 2022，请在项目属性中将平台工具集改为 **v143**。
