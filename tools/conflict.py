"""Run the six-line example used by the interactive merge lab and report."""
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory
import shlex

ROOT = Path(__file__).resolve().parents[1]
BASE = '课程　数据结构\n时间　08:00\n周次　第 12 周\n教室　R201\n班级　01 班\n备注　带教材\n'
LEFT = BASE.replace('08:00', '09:30').replace('R201', 'R305')
RIGHT = BASE.replace('R201', 'R402').replace('带教材', '带电脑')
RESOLVED = RIGHT.replace('08:00', '09:30')


def experiment(path):
    file = path/'schedule.txt'

    def gitlet(*args):
        p = run([ROOT/'gitlet', *args], cwd=path, text=True, check=True, capture_output=True)
        print('$ gitlet', shlex.join(args))
        print(p.stdout, end='')
        return p.stdout

    def record(message, text):
        file.write_text(text, encoding='utf8')
        gitlet('add', file.name)
        return gitlet('commit', message).split()[1]

    gitlet('init')
    record('original', BASE)
    gitlet('branch', 'review')
    left = record('local', LEFT)
    gitlet('checkout', 'review')
    right = record('other', RIGHT)
    gitlet('checkout', 'master')
    assert 'overlaps 1' in gitlet('preview', '--auto', 'review')
    assert file.read_text() == LEFT
    gitlet('merge', '--auto', 'review')
    raw = file.read_text()
    print(raw)
    assert '09:30' in raw and '带电脑' in raw and raw.count('<<<<<<< HEAD') == 1
    gitlet('merge', '--abort')
    assert file.read_text() == LEFT
    gitlet('merge', '--auto', 'review')
    file.write_text(RESOLVED, encoding='utf8')
    gitlet('add', file.name)
    gitlet('diff', '--staged', file.name)
    gitlet('merge', '--continue')
    assert left+' + '+right in gitlet('graph')
    gitlet('fsck')
    assert file.read_text() == RESOLVED
    print(file.read_text())


if __name__ == '__main__':
    with TemporaryDirectory() as d:
        experiment(Path(d))
