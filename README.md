# Platen｜热压薄板温度复核

供实验室比较分区供热方案。输入为本地合成数据，输出包括面内温度、各边交换热量、保温连续性和局部冷热区。只计算等厚板面内的瞬态导热，未建模厚向梯度、机械变形或电化学反应。不能据此设定实际产线安全限值。

## 离线运行

在 Linux 上使用 Clang 14、CMake 3.25、C++17 和标准库。普通构建和 AddressSanitizer 构建相互独立。默认在 /tmp/platen-check 构建，可用 BUILD_ROOT 改变位置。

```sh
sh verify.sh build
sh verify.sh test
sh verify.sh demo
```

test 经 CTest 运行解析解、业务流程及工况，在 ASan 下复跑并额外检查窄板和局部过热。demo 分段执行复合板工况、从第一阶段恢复、导出最终数据，再单独测普通构建 full 工况的 Linux 进程峰值驻留内存。也可以直接构建。

```sh
cmake -S . -B build -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build -V
build/platen cases/laminate.plate --stop 1 --out first
build/platen cases/laminate.plate --resume first/restart.plate --inspect
build/platen cases/laminate.plate --resume first/restart.plate --out final
build/platen cases/full.plate --limit-kib 65536
```

--stop 是完成阶段数，从 1 开始。--inspect 只读断点。--out 需要新目录和已存在的父目录，写完后整体改名，请勿并发写同一目标。断点写入使用同一文件系统的硬链接。--limit-kib 读取 /proc/self/status 的 VmHWM，超限返回 3。读写、参数或求解错误返回 2。成功计算返回 0，工艺结论见 RESULT。部分计算总为 PENDING。最终有任何超温为 OVERHEAT，否则任一区时长不足为 SHORT，其余为 PASS。

## 工况格式

纯文本，空白分列，# 后为注释。各项独立一行，字段顺序见 cases/laminate.plate。材料与测区在第一段前声明，阶段按文件顺序执行。名字由英文字母、数字、下划线和连字符组成，最多 40 字符。所有位置为从左下角开始的零基网格索引。矩形依次为左、下、右、上，不含右和上。

|记录|字段和单位|
|---|---|
|mesh|横纵格数、宽、高、厚，长度用米。每方向 1 至 4096 格，全板至多 1048576 格|
|base|两个轴向导热系数 W/(m·K)、体积热容 J/(m³·K)、初温 ℃|
|insert|矩形后接同 base 的材料参数，嵌件彼此不得重叠|
|control|最大步长 s、重试下限 s、局部时间误差容限 K、每次线性求解迭代上限。贴合阶段终点时允许更短的末步|
|zone|测区名、矩形、保温下限与上限 ℃、要求连续秒数、绝对上限 ℃。允许交叠|
|phase|阶段名、持续秒数、hold 或 idle。阶段内允许多行 edge 和 power，以 end 结束|
|edge|west、east、south 或 north，后接 bath 和两个壁温，或 flux 和两个向内热流密度 W/m²，或 film、换热系数 W/(m²·K) 和两个环境温度|
|power|矩形、起点与终点总功率 W，均分到该矩形内的格子，重叠可叠加，负值抽热|

每段重置外部载荷，缺省绝热且无源。两端给定量在阶段内线性变化。规定至少一个 hold 段。测区所有格同时处于闭温区才计时，相邻 hold 段可以延续，idle 清空当前连续时长。达到一次即留存首次达标时刻。任何阶段超过绝对上限均否决，包括初温和冷却后的回热。累计秒数不能替代最长连续秒数。

## 数值约定与复核

采用单元中心有限体积法，热容为体积热容乘单元体积。相邻半格热阻串联，同一内面热流反向计入邻格。指定壁温用半格热阻，膜换热另加膜阻。热输入为正。面内各向异性轴与网格对齐。

Crank–Nicolson 隐式推进，用对角预条件共轭梯度法解温度增量，线性残差二范数相对初始值限为 1e-12。对比整步与两个半步，以温度最大差的三分之一估计局部时间误差。只接纳两半步，失败减步，达到下限或步数预算时报错。逐半步积分外部通量并检查储能变化。测区在接纳的半步端点间作分段线性插值，求所有格有效时段交集。极短峰值受步长分辨率限制，局部容差不保证全局误差，临界结果应细化网格和时间作对照。

tests/reference.cpp 用连续余弦模态和混合边界正弦模态验证 12、24、48 格的空间收敛，另用单格精确指数响应验证时间阶，用分层稳态解析热阻核对膜端和界面。tests/workflow.cpp 检查试步隔离、超温优先级、持久化和恢复前后一致性。full.plate 是 384×256 的双阶段内存工况，普通构建不导出文件时预算 64 MiB。示例参数为教学设定。

## 导出与续算

- temperature.csv 为当前场及单元中心物理坐标。energy.csv 分阶段列热源、四边交换、储能改变量、闭合残差和步长统计。
- endpoints.csv 为阶段末测区极值与均温。zones.csv 保存连续、累计与首次达标时刻，超温量为按区面积平均的正超限温差时间积分。控制台 pass_at 为负表示尚未达标。
- regions.csv 仅描述当前场，分过冷、过热但未超限、超过绝对上限三类。每区四邻接分片，边界按区裁切，plate_edge 仅看物理外沿。偏离量相对保温区间，按类别和面积积分降序排列。历史超温即使当前已冷却仍见 zones.csv。
- report.txt 为控制台摘要。restart.plate 是阶段末快照，包含温度、阶段账与测区历史。配方按统一换行后的原文绑定，改动注释也需要重算。摘要校验用于发现意外损坏，不提供身份认证。仅在相同版本、相同工况下恢复。
