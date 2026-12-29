# Gitlet 版本控制系统

两人从同一张课表出发，一人改教室，另一人加时间。直接推送会被拒绝。取回对方的历史，合并两份修改后，再推送就能保留两人的工作。这个例子贯穿程序、报告和演示。

[实验报告](doc/数据结构课程设计报告.docx)　[PDF 预览](doc/数据结构课程设计报告.pdf)　[讲解视频](doc/Gitlet讲解.mp4)　[离线回放](doc/课表协作回放.html)

[三方合并实验室](doc/三方合并实验室.html)　[答辩演示提纲](doc/答辩演示提纲.md)

## 三步复现

在 macOS 或 Linux 上准备支持 C++17 的编译器、Make 和 Python 3.9+。程序使用标准库及 POSIX 文件操作，Python 仅用于测试与演示。无需下载第三方包。

```sh
make
make test
make demo
```

最后一条命令在临时目录 A、B 中重演六步实验，结束时自动清理。第四步出现 `Please pull down remote changes before pushing.` 是预期的拒绝，第六步应显示 `commits=5  merges=1  blobs=3  file_refs=6`。要生成一次新的交互回放，执行 `python3 tools/demo.py replay.html`，用浏览器打开本地文件。回放展示采集到的状态，点节点查看快照，左右键翻步。提交编号含时间，每次可能变化。

## 手动试一次冲突

在项目根目录执行下面的命令。子 shell 只使用新建的临时目录，退出后回到原位置。

```sh
(
  set -eu
  G="$PWD/gitlet"
  cd "$(mktemp -d)"
  "$G" init
  echo R201 > room.txt
  "$G" add room.txt
  "$G" commit base
  "$G" branch review
  echo R305 > room.txt
  "$G" add room.txt
  "$G" commit local
  "$G" checkout review
  echo R402 > room.txt
  "$G" add room.txt
  "$G" commit other
  "$G" checkout master
  "$G" preview review
  "$G" merge --mark review
  cat room.txt
  "$G" graph
  "$G" fsck
)
```

预览会列出 `conflict  room.txt`。带标记合并将 R305 与 R402 都写进一份双亲快照，可继续编辑、暂存、提交。若把合并命令改成 `merge review`，按课程的默认冲突规则得到 R402。

## 同一个文件里的两种修改

运行 `make lab` 重建 [三方合并实验室](doc/三方合并实验室.html) 的首个示例。也可以在上面手动实验的子 shell 中，用以下命令替换从 `preview review` 开始的部分。

```sh
"$G" preview --auto review
"$G" merge --auto review
"$G" status
echo R402 > room.txt
"$G" add room.txt
"$G" diff --staged room.txt
"$G" merge --continue
"$G" graph
```

- `diff FILE` 比较暂存区与工作文件，`diff --staged FILE` 比较当前提交与暂存区。
- 显式使用 `--auto` 时，先按文件编号判定，双方都改动的文本再逐行对齐。干净的结果直接提交，重叠时暂停，写入包含 HEAD、BASE、OTHER 的三方标记，返回码为 0。请根据 `status` 判断是否仍在合并中。
- 暂停时只允许暂存本次涉及的文件。编辑后 `add`，或用 `rm` 选择删除。所有冲突处理完再 `merge --continue`。如果选择 `merge --abort`，本次合并包括已暂存的解法会被放弃。尚有未暂存编辑时程序拒绝覆盖，请先另存或确认并暂存。
- 自动模式遇到删除与修改相撞、含 NUL 的冲突文件，或裁去公共前后缀后仍超过 2,500 万个匹配格的区域会停止。重复行可能有多种对齐，采用最左最优切分。图上多个最优基点按距离及编号确定性地选一个。
- 网页在浏览器内独立演算，显示完整小矩阵。命令行的 [lines.cpp](src/lines.cpp) 使用 Hirschberg 分治及两条滚动行。网页采用 LF，适合短文本演示。输入修改会重置此前选择。

## 怎样核对结果

| 命令 | 核对内容 |
| --- | --- |
| `make test` | 39,200 对图基点、50,000 节点长链、64 种文件组合、21,129 对行对齐、25 项命令行测试与 11 个中断及拒绝场景 |
| `make mirror` | 另需 Node.js 18+。用固定种子对照 5,000 组 C++ 与网页合并结果和冲突数 |
| `make bench` | 在临时目录实建四组磁盘历史。两条执行路径先核对邻接表，再交替测量各 11 次。输出 CSV 到终端 |
| `make demo`、`make lab` | 分别重演双仓库推送和同文件局部冲突，在临时目录内运行 |

[本次测量记录](doc/benchmark.csv)中，256 次提交、每次 512 个路径时，查询基点的中位耗时由 38.983 ms 降至 6.776 ms。每次只有 1 个路径时，耗时从 3.978 ms 降至 3.741 ms。计时包括读提交、建图、验环和求基点。两种方案都从磁盘读取完整提交，改进方案延后建立路径索引，减少了树节点的构造和释放。


## 命令索引

以下均省略可执行文件名 `./gitlet`。带空格的消息或路径需要加引号。

| 操作 | 用法 | 结果 |
| --- | --- | --- |
| 初始化 | `init` | 建立 .gitlet 和初始分支 master |
| 暂存 | `add FILE`、`rm FILE` | 捕获当前字节或取消新增。删除已跟踪文件时同步移除工作副本 |
| 提交 | `commit MESSAGE` | 继承父快照，应用索引，移动当前指针 |
| 查看 | `log`、`global-log`、`find MESSAGE` | 第一父链、全部提交按编号排序、精确匹配 |
| 状态 | `status` | 分支、暂存、删除、未暂存变更、未跟踪文件 |
| 单文件恢复 | `checkout -- FILE`、`checkout ID -- FILE` | 从当前或历史快照覆盖一份工作文件 |
| 分支 | `branch NAME`、`checkout NAME`、`rm-branch NAME` | 创建、切换、删除分支 |
| 回退 | `reset ID` | 重置分支和已跟踪文件，清空暂存区 |
| 合并 | `merge NAME`、`merge --mark NAME` | 祖先判定、快进或三方合并 |
| 远程登记 | `add-remote NAME PATH/.gitlet`、`rm-remote NAME` | 保存或移除目录映射 |
| 传输 | `push NAME BRANCH`、`fetch NAME BRANCH`、`pull NAME BRANCH` | 快进推送、抓取跟踪分支、抓取后合并 |
| 观察 | `preview NAME`、`graph`、`fsck` | 只读预览基点与路径、列出父边、检查对象及引用 |

## 如何读代码

1. 从 [stageFile 和 commit](src/main.cpp) 开始，观察文件字节在哪一步被读取。再看 [saveIndex](src/store.cpp) 如何让暂存区跨进程保留。
2. [graph.hpp](src/graph.hpp) 把历史当作从子节点指向父节点的有向无环图。链表队列完成 BFS，哈希表去重，有序映射保存文件树。图上选基点的平均时间为 O(V + E)，加载快照的开销另计。
3. [choose](src/merge.hpp) 只比较三个对象编号。[merge.cpp](src/merge.cpp) 决定选择哪份内容、如何写入，以及何时可以移动远程分支。
4. [图算法对照](tests/graph.cpp) 用 Floyd–Warshall 和穷举作独立判定。[命令测试](tests/cli.py) 在两个临时仓库中启动独立进程，核对退出码、文件内容和指针。

## 实现范围

- 仅管理当前目录顶层普通文件。名称区分大小写的行为受文件系统影响。不要使用仅大小写不同的路径或分支名。仅保存文件内容，不保存权限、链接和目录树。
- 文件与提交使用八位 djb2 编号。提交记录加入分支名和有序路径清单。该格式用于课内实验，与真实 Git 仓库不互通。已有对象同号异内容时拒绝覆盖。
- 单文件检出和 reset 会覆盖相应的本地改动，请在实验目录运行。切换分支与合并要求暂存区为空。普通合并冲突默认取对方，可先 preview。启用 --mark 时，二进制冲突会停止。
- 远程命令使用另一处可访问的 Gitlet 目录。按编号复用已有对象，传输时检查完整可达历史。fetch 更新跟踪分支，push 不自动刷新本地跟踪指针。切换离开跟踪分支后再抓取。
- 每个仓库使用非阻塞文件锁。更新失败时可能留下未引用对象，分支指针在对象准备好之后才发布。批量写入前持久化 .gitlet/undo。进程异常退出后，下次打开仓库时核对所有写前和写后内容，再逆序恢复。检测到第三种内容、路径异常或日志损坏会拒绝恢复。日志包含原始内容，读写成本随改动字节数增加。未实现断电持久性保证。

课程依据见[期末大作业](https://my.feishu.cn/wiki/XeKzwk21aiMKdGkO5BqcKCuLnyd)和[C-Gitlet 设计文档](https://ai.feishu.cn/docx/UgJXdY53KoqDOAxHw8zcA10Sn9g)。实验录像使用本机中文合成旁白，画面来自随附回放、源码与测试输出。
