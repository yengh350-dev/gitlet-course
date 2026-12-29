"""Replay the experiment in two disposable directories. No existing repo is touched."""
import json
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def experiment(tmp):
    folders = {'A': tmp/'A', 'B': tmp/'B'}
    for path in folders.values():
        path.mkdir()
    steps, console = [], []

    def run(at, *args, reject=False):
        p = subprocess.run([ROOT/'gitlet', *args], cwd=folders[at],
                           text=True, capture_output=True)
        assert p.returncode == int(reject), (args, p.stdout, p.stderr)
        console.append([at, 'gitlet '+shlex.join(args), (p.stdout+p.stderr).strip(), reject])
        return p.stdout.strip()

    def write(at, name, value):
        (folders[at]/name).write_text(value+'\n')
        console.append([at, f'echo {value} > {name}', '', False])

    def finish(title, desc, focus):
        nodes, refs, disk = {}, {}, {}
        for at, folder in folders.items():
            meta = folder/'.gitlet'
            for path in sorted((meta/'commits').iterdir()):
                rows = path.read_text().splitlines()
                fields = dict(x.split(':', 1) for x in rows[:6])
                tree = {}
                for line in rows[6:]:
                    name, blob = line[5:].rsplit(' ', 1)
                    tree[name] = (meta/'blobs'/blob).read_text().strip()
                nodes[path.name] = dict(label=fields['message'], tree=tree,
                    parents=[fields[k] for k in ('parent', 'merge_parent') if fields[k]])
            for path in sorted((meta/'branches').rglob('*')):
                if path.is_file():
                    refs[at+' / '+str(path.relative_to(meta/'branches'))] = path.read_text().strip()
            disk[at] = {p.name: p.read_text().strip() for p in sorted(folder.glob('*.txt'))}
        steps.append(dict(title=title, desc=desc, nodes=nodes, refs=refs, disk=disk,
                          terminal=console.copy(), focus=focus))
        console.clear()

    run('A','init')
    run('B','init')
    write('A','room.txt','R201')
    run('A','add','room.txt')
    write('A','room.txt','R305')
    base = run('A','commit','room').split()[1]
    assert (folders['A']/'room.txt').read_text().strip()=='R305'
    finish('提交保存的是哪一间教室？','暂存时写的是 R201。之后把工作文件改为 R305，再提交。点击图中的 room，比较快照和 A 的工作目录。',base)
    assert steps[-1]['nodes'][base]['tree']['room.txt']=='R201'
    run('A','checkout','--','room.txt')
    run('A','add-remote','peer','../B/.gitlet')
    run('A','push','peer','master')
    finish('把第一版课表交给 B','先从提交中恢复 R201，再把它推送给 B。两个 master 现在指向同一个提交，A 和 B 的工作文件也一致。',base)
    write('A','time.txt','09:30')
    run('A','add','time.txt')
    left=run('A','commit','time').split()[1]
    write('B','room.txt','R402')
    run('B','add','room.txt')
    right=run('B','commit','move').split()[1]
    finish('两边分别修改时间和教室','A 增加了上课时间，B 把教室换到 R402。两次提交都指向 room，从任一方沿父边回溯都到不了另一方。',right)
    run('A','push','peer','master',reject=True)
    run('A','fetch','peer','master')
    run('A','preview','peer/master')
    finish('为什么这次推送会失败？','B 的 move 不在 A 的祖先集合里。先取回远程历史，预览显示教室取自对方、时间保留本地。此时 A 的教室仍为 R201。',base)
    assert steps[-1]['disk']['A']['room.txt']=='R201'
    run('A','pull','peer','master')
    merged=(folders['A']/'.gitlet/branches/master').read_text().strip()
    finish('一次合并，保留两条来路','合并基点为 room。新提交按顺序记录 time 和 move 两个父节点，并把 09:30 与 R402 写进同一份快照。',merged)
    assert steps[-1]['nodes'][merged]['parents']==[left,right]
    run('A','push','peer','master')
    run('B','fsck')
    run('A','fetch','peer','master')
    finish('第二次推送为什么能成功？','沿第二条父边就能到达 B 原先的 move。B 可以安全快进。两边工作目录和分支指针都相同，六次文件引用只需三个内容对象。',merged)
    assert steps[-1]['disk']['A']==steps[-1]['disk']['B']=={'room.txt':'R402','time.txt':'09:30'}
    assert len(set(steps[-1]['refs'].values()))==1
    return steps


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as d:
        steps=experiment(Path(d))
    for i,s in enumerate(steps,1):
        print(f"\n{i}. {s['title']}")
        for at,cmd,result,_ in s['terminal']:
            print(f'{at} $ {cmd}')
            if result:
                print(result)
    if len(sys.argv)==2:
        template=(ROOT/'tools/replay.html').read_text()
        Path(sys.argv[1]).write_text(template.replace('__TRACE__',json.dumps(steps,ensure_ascii=False)))
