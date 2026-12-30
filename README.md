# Stellar Tide Engine

**A local sliding-tile puzzle solver for Windows x64.** C++20 · AVX2 · Direct3D 11 · [USPI 1.0](https://github.com/TTclubRmat/USPI)

数字华容道求解引擎。提供 5.5 主版本、5.4 兼容版本及独立的 5.5 推理权重包。可由 [S.T Puzzle Solver](https://github.com/TTclubRmat/ST-Puzzle-Solver) 或其他 USPI 客户端驱动，不需要联网。

[下载引擎和权重](https://github.com/TTclubRmat/Stellar-Tide-Engine/releases/tag/v5.5.0) · [算法说明](docs/algorithms.md) · [权重与文件格式](weights/README.md) · [English quick start](#english-quick-start)

## 运行

Windows 10/11 x64，处理器须支持 AVX2。使用 GPU 时需要支持 Direct3D 功能级别 11.0 的显卡。两款引擎均包含可独立运行的 CPU 方案，无需安装 Python、CUDA 或 .NET。

1. 解压所需的引擎包，保留 EXE 同目录的 `Models` 和 `slide4.db`。
2. 在支持 USPI 的 GUI 中选择 `Engines/5.5/Stellar Tide Engine 5.5.exe`。引擎通过标准输入输出通信，单独启动时等待请求。
3. 如需另装权重，解压权重包，使用 5.5 引擎的模型导入功能载入 `.stmodel`。常规引擎包已内置对应权重。

| 棋盘 | 方法 | 结果 |
|---|---|---|
| 3×3 | 从目标反向广度优先搜索 | 完成精确搜索时给出最短解 |
| 4×4 | 可加模式数据库与迭代加深搜索 | 完成精确搜索时给出最短解 |
| 5×5～10×10 | 神经网络引导的多路束搜索、局部缩短、独立的有界证明搜索 | 返回已验证的可行路线和上下界，仅上下界相等时报告最短解 |

默认 CPU。GPU 负责批量推理并与 CPU 路线竞争，耗时取决于硬件和驱动。终止搜索或到达时限时，已有候选均须通过完整回放。给定合法的 `incumbent` 时，返回路线不会更长。限时为协作式，设备调用和线程退出会有少量延迟。高阶问题不保证在指定时限内证明最优。

## 第一组请求

在解压目录的 PowerShell 执行下列命令。每行输入一个 JSON 对象。响应可包含 `progress` 通知，最终结果按 `id` 匹配。

```powershell
@(
  '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"1.0"}}'
  '{"jsonrpc":"2.0","id":2,"method":"solve","params":{"board":{"width":3,"height":3,"tiles":[1,2,3,4,0,8,7,6,5]},"maxSolutions":2}}'
) | & ".\Engines\5.5\Stellar Tide Engine 5.5.exe"
```

这盘棋有两条 6 步最短路线，`DRULDR` 和 `RDLURD`。方向为**空格移动方向**，一步只移动一格。协议不保证多条路径的返回顺序。

## 从源码构建

安装 PowerShell 7、Visual Studio 2022 的“使用 C++ 的桌面开发”工具和 Windows SDK，确保包含 `fxc.exe`、资源编译器及 D3DKMT 头文件。在仓库根目录执行以下命令。

```powershell
pwsh -File ./build.ps1
```

构建脚本校验 46 个权重文件、编译 6 组计算着色器、从棋盘规则生成 4×4 模式数据库，并在 `out/Engines/` 中分别创建 5.5 和 5.4。普通 Git 克隆包含所需权重和 JSON 头文件。编译时不依赖其他私有仓库或训练体系。

可选测试和分发使用 Python 3.10+ 标准库。测试在临时副本中验证 CPU、已声明的显卡、停止、限时、路线继承、多个等长解与模型往返。

```powershell
python tests/protocol.py out
python package.py
```

发布包位于 `dist/`，按构建清单取文件，不包含本机用户导入的模型。

## 许可与范围

- 引擎程序、算法、计算着色器及构建脚本按 [AGPL-3.0-only](LICENSE) 发布。
- 内置权重与推理查找表按 [Apache-2.0](weights/LICENSE) 发布。第三方 JSON 组件保留原 MIT 许可，详见 [NOTICE](NOTICE.md)。
- 本仓库对应 Windows USPI 桌面引擎。未包含网站后端、其他实验版本、训练源码、训练样本生成工具、数据集或训练状态。

## English quick start

Download the [Windows binaries](https://github.com/TTclubRmat/Stellar-Tide-Engine/releases/tag/v5.5.0) or run `pwsh -File ./build.ps1` with VS 2022 C++ tools and the Windows SDK. Select the executable from a USPI client. The engine supports square boards from 3×3 through 10×10. Directions describe the blank. A returned solution is certified shortest only when the proven lower bound equals the validated path length. Both CPU and optional D3D11 acceleration are local. The runtime and model weights have separate licenses.
