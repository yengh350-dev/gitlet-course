# Gitlet 版本控制系统

两人从同一张课表出发，一人改教室，另一人加时间。直接推送会被拒绝。取回对方的历史，合并两份修改后，再推送就能保留两人的工作。这个例子贯穿程序、报告和演示。

[实验报告](doc/数据结构课程设计报告.docx)　[PDF 预览](doc/数据结构课程设计报告.pdf)　[讲解视频](doc/Gitlet讲解.mp4)　[离线回放](doc/课表协作回放.html)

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
- 每个仓库使用非阻塞文件锁。更新失败时可能留下未引用对象，分支指针在对象准备好之后才发布。普通异常尝试回滚，无法保证进程中断或断电后的多文件原子性。

课程依据见[期末大作业](https://my.feishu.cn/wiki/XeKzwk21aiMKdGkO5BqcKCuLnyd)和[C-Gitlet 设计文档](https://ai.feishu.cn/docx/UgJXdY53KoqDOAxHw8zcA10Sn9g)。实验录像使用本机中文合成旁白，画面来自随附回放、源码与测试输出。
