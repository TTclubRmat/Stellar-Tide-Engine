# Stellar Tide 推理权重

**简体中文** · [English](README.en.md)

[下载 5.5 权重包](https://github.com/TTclubRmat/Stellar-Tide-Engine/releases/download/v5.5.0/Stellar-Tide-5.5-weights.zip) · [文件校验值](https://github.com/TTclubRmat/Stellar-Tide-Engine/blob/v5.5.0/weights/SHA256SUMS) · [引擎使用说明](https://github.com/TTclubRmat/Stellar-Tide-Engine)

[Apache-2.0](LICENSE) · 版权所有 © 2026 TTclubRmat 及贡献者

这里存放 Windows 版 Stellar Tide Engine 使用的数值权重和查找表。5.5 是当前主版本，源码仓库也保留了与 5.4 引擎匹配的权重。单独下载的 5.5 权重包含一个可导入的 `.stmodel` 文件。

| 模型 ID | 格式版本 | 文件数 | 用途 |
|---|---|---:|---|
| v5_5_001 | 5.5 | 28 | 5×5 至 10×10，包含 6×6 的 wide 和 fresh 组件 |
| v5_4_001 | 5.4 | 18 | 5×5 至 10×10，供 5.4 使用 |

引擎按棋盘尺寸和设备选择子模型。`cpu` 是沿用的目录名，CPU 推理和 Direct3D 11 计算使用同一组文件。3×3 与 4×4 的精确算法无需神经网络估值。

## 文件格式

原始文件按小端顺序存放 32 位浮点数。每个模型需要 `weights/SHA256SUMS` 中相应 ID 下的全部文件。`.inv` 文件包含反向视图的配套参数，`.lut` 文件包含对应尺寸的推理查找表。请保留全部配套文件。

可导入的权重包以 8 个 ASCII 字节 `STPM0001` 开头，紧接着是 **1 个二进制字节**，其十进制值为 55 或 54。后续各段按原始文件名的 ASCII 升序排列，仅包含数值数据。[layout()](https://github.com/TTclubRmat/Stellar-Tide-Engine/blob/v5.5.0/src/model.h) 定义了每个文件的名称与字节数。加载时引擎检查版本、长度、数值范围及文件结尾。可通过 `model.export` 和 `model.import` 交换权重包。

## 适用范围

这些格式仅供 Stellar Tide 使用。USPI 允许其他引擎自行选择模型架构。神经网络用于引导搜索，所得路径可能长于最短路径。发行内容不含优化器状态、训练数据集、样本生成器和训练程序。
