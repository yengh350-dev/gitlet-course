"""Crash testing uses a separate instrumented executable, never the release build."""
import os
from pathlib import Path
import subprocess
import tempfile
from cli import call, BIN


def crash(p, after, *args):
    proc = subprocess.run([BIN.with_name('gitlet_fault'), *args], cwd=p,
                          env={**os.environ, 'GITLET_STOP_AFTER':str(after)})
    assert proc.returncode == 86 and (p/'.gitlet/undo').is_file()


def fixture(folder):
    call(folder,'init')
    call(folder,'branch','empty')
    for i in range(3):
        f = folder/f'{i} 课.txt'
        f.write_bytes(bytes([0,10,i,255]))
        call(folder,'add',f.name)
    call(folder,'commit','v1')
    return snapshot(folder)


def snapshot(folder):
    return {p.name:p.read_bytes() for p in folder.glob('*.txt')}


def run():
    for k in range(5):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)
            before=fixture(p)
            crash(p,k,'checkout','empty')
            assert '*master' in call(p,'status')
            assert snapshot(p)==before
            assert not (p/'.gitlet/undo').exists()
            assert 'OK' in call(p,'fsck')
    for k in range(4):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)
            fixture(p)
            (p/'extra').write_text('new')
            call(p,'add','extra')
            before=call(p,'log'),call(p,'status')
            crash(p,k,'commit','interrupted')
            assert (call(p,'log'),call(p,'status'))==before
            call(p,'commit','retry')
            assert 'retry' in call(p,'log')
    with tempfile.TemporaryDirectory() as d:
        p=Path(d)
        fixture(p)
        crash(p,2,'checkout','empty')
        (p/'0 课.txt').write_text('edited after crash')
        call(p,'status',bad='edited after interruption')
        assert (p/'0 课.txt').read_text()=='edited after crash'
        assert not (p/'1 课.txt').exists()
        (p/'0 课.txt').unlink()
        call(p,'status')
        assert len(snapshot(p))==3
    with tempfile.TemporaryDirectory() as d:
        p=Path(d)
        fixture(p)
        crash(p,1,'checkout','empty')
        undo=p/'.gitlet/undo'
        undo.write_bytes(undo.read_bytes()[:-1])
        call(p,'status',bad='Damaged transaction')
        assert len(snapshot(p))==2
    print('Recovery: 9 interruption points, 2 refusal cases passed')


if __name__=='__main__':
    run()
