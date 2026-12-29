#!/bin/sh
set -eu
cd "$(dirname "$0")"
printf '\nGitlet  |  实验一　两份课表的提交历史\n'
make demo
printf '\nGitlet  |  实验二　同一份课表的局部冲突\n'
make lab
printf '\n两个实验均已通过。若要编辑课表，请打开 doc/三方合并实验室.html。\n'
if [ -t 0 ]; then
  printf '按回车键退出。'
  read -r line || true
fi
