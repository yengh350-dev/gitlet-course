"""Black-box tests. Every call launches a new process, always under a temp dir."""
import fcntl
from pathlib import Path
import subprocess
import tempfile
import unittest

BIN = Path(__file__).resolve().parents[1] / 'gitlet'


def call(folder, *args, bad=None):
    p = subprocess.run([BIN, *args], cwd=folder, capture_output=True, text=True)
    if bad is None:
        if p.returncode or p.stderr:
            raise AssertionError((args, p.returncode, p.stdout, p.stderr))
    elif p.returncode != 1 or bad not in p.stderr:
        raise AssertionError((args, bad, p.returncode, p.stderr))
    return p.stdout.strip()


class Gitlet(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.a, self.b = Path(tmp.name)/'A', Path(tmp.name)/'B space'
        self.a.mkdir()
        self.b.mkdir()
        self.meta = self.a/'.gitlet'
        self.g('init')
        self.h('init')

    def g(self, *args, **kw):
        return call(self.a, *args, **kw)

    def h(self, *args, **kw):
        return call(self.b, *args, **kw)

    def record(self, value, name='x', msg='update', remote=False):
        folder, cmd = (self.b, self.h) if remote else (self.a, self.g)
        (folder/name).write_text(value)
        cmd('add', name)
        return cmd('commit', msg).split()[1]

    def connect(self):
        self.g('add-remote', 'peer', '../B space/.gitlet')

    def fork(self):
        base = self.record('base')
        self.g('branch', 'dev')
        left = self.record('left')
        self.g('checkout', 'dev')
        right = self.record('right')
        self.g('checkout', 'master')
        return base, left, right

    def test_initial(self):
        self.g('init', bad='already exists')
        self.assertIn('commit 00000000', self.g('log'))
        self.assertEqual((self.meta/'branches/master').read_text().strip(), '00000000')
        call(self.a.parent, 'log', bad='Not in an initialized')
        self.g(bad='Please enter a command')
        self.g('xyz', bad='No command')
        self.g('add', bad='Incorrect operands')
        self.g('commit', ' ', bad='enter a commit message')
        self.g('commit', 'x', bad='No changes')
        self.g('add', 'missing', bad='File does not exist')

    def test_snapshot(self):
        f = self.a/'初稿 1.txt'
        f.write_bytes(b'A\x00B')
        self.g('add', f.name)
        f.write_bytes(b'A\x00C')
        self.assertIn(f.name+' (modified)', self.g('status'))
        self.g('commit', 'v1')
        self.g('checkout', '--', f.name)
        self.assertEqual(f.read_bytes(), b'A\x00B')
        self.g('add', f.name)
        self.g('commit', 'noop', bad='No changes')
        self.record('', 'empty')
        self.g('checkout', '--', 'empty')
        self.assertEqual((self.a/'empty').read_bytes(), b'')

    def test_remove_readd(self):
        self.record('v1')
        self.g('rm', 'x')
        self.assertFalse((self.a/'x').exists())
        self.assertIn('Removed Files ===\nx', self.g('status'))
        (self.a/'x').write_text('v1')
        self.g('add', 'x')
        self.g('commit', 'noop', bad='No changes')
        self.g('rm', 'x')
        self.g('commit', 'delete')
        self.g('checkout', '--', 'x', bad='does not exist in that commit')
        (self.a/'new').write_text('x')
        self.g('add', 'new')
        self.g('rm', 'new')
        self.assertTrue((self.a/'new').exists())
        self.record('v2')
        (self.a/'x').write_text('staged')
        self.g('add', 'x')
        (self.a/'x').write_text('private')
        self.g('rm', 'x', bad='Local modification')
        self.assertEqual((self.a/'x').read_text(), 'private')
        self.assertIn('Staged Files ===\nx', self.g('status'))

    def test_find_reset_prefix(self):
        a = self.record('a')
        b = self.record('b')
        self.assertEqual(set(self.g('find', 'update').split()), {a, b})
        self.g('find', 'n/a', bad='Found no commit')
        self.g('checkout', a, '--', 'x')
        self.assertEqual((self.a/'x').read_text(), 'a')
        self.g('add', 'x')
        self.g('reset', b)
        self.assertEqual((self.a/'x').read_text(), 'b')
        self.g('commit', 'noop', bad='No changes')
        self.g('reset', a)
        self.assertNotIn(b, self.g('log'))
        self.assertIn(b, self.g('global-log'))
        self.g('reset', '0000000')
        self.assertFalse((self.a/'x').exists())

    def test_branch_validation(self):
        self.g('branch', 'master', bad='already exists')
        self.g('rm-branch', 'master', bad='Cannot remove')
        self.g('merge', 'master', bad='itself')
        self.g('checkout', 'master', bad='No need')
        self.g('branch', 'dev')
        self.g('rm-branch', 'dev')
        self.g('checkout', 'dev', bad='No such')
        self.g('branch', '../dev', bad='top-level')
        self.g('add', '../y', bad='top-level')
        (self.a/'sym').symlink_to(self.b)
        self.g('add', 'sym', bad='regular file')

    def test_fast_forward(self):
        self.g('branch', 'dev')
        self.g('checkout', 'dev')
        self.record('dev')
        self.g('checkout', 'master')
        self.assertIn('fast-forwarded', self.g('merge', 'dev'))
        self.assertIn('*master', self.g('status'))
        self.assertIn('ancestor', self.g('merge', 'dev'))
        self.assertEqual((self.a/'x').read_text(), 'dev')

    def test_merge_preview(self):
        base, left, right = self.fork()
        before = self.g('graph')
        self.assertIn('base '+base, self.g('preview', 'dev'))
        self.assertEqual(before, self.g('graph'))
        self.assertIn('theirs', self.g('merge', 'dev'))
        self.assertEqual((self.a/'x').read_text(), 'right')
        self.assertIn('Merge: '+left+' '+right, self.g('log'))
        self.assertIn('ancestor', self.g('merge', 'dev'))

    def test_markers(self):
        self.fork()
        self.g('merge', '--mark', 'dev')
        self.assertEqual((self.a/'x').read_text(), '<<<<<<< HEAD\nleft\n=======\nright\n>>>>>>>\n')

    def test_disjoint_delete(self):
        self.record('v1')
        self.g('branch', 'dev')
        self.record('A', 'a')
        self.g('checkout', 'dev')
        self.g('rm', 'x')
        self.record('B', 'b')
        self.g('checkout', 'master')
        self.g('merge', 'dev')
        self.assertFalse((self.a/'x').exists())
        self.assertEqual((self.a/'a').read_text()+(self.a/'b').read_text(), 'AB')

    def test_protection(self):
        self.g('branch', 'dev')
        self.record('A', 'a')
        self.record('Z', 'z')
        self.g('checkout', 'dev')
        (self.a/'z').write_text('private')
        self.g('checkout', 'master', bad='untracked')
        self.assertFalse((self.a/'a').exists())
        self.assertEqual((self.a/'z').read_text(), 'private')
        self.assertIn('*dev', self.g('status'))
        (self.a/'z').unlink()
        self.g('checkout', 'master')
        (self.a/'a').write_text('unsaved')
        self.g('checkout', 'dev', bad='Local modification')
        self.assertEqual((self.a/'a').read_text(), 'unsaved')

    def test_lock_and_corruption(self):
        self.record('v')
        with (self.meta/'lock').open() as f:
            fcntl.flock(f, fcntl.LOCK_EX)
            self.g('status', bad='busy')
        next((self.meta/'blobs').iterdir()).write_text('corrupt')
        self.g('fsck', bad='Corrupt blob')
        self.g('checkout', '--', 'x', bad='Corrupt blob')
        self.assertEqual((self.a/'x').read_text(), 'v')

    def test_remote_failures(self):
        self.connect()
        self.g('add-remote', 'peer', 'abc', bad='already exists')
        self.g('fetch', 'peer', 'dev', bad='does not have')
        self.g('rm-remote', 'peer')
        self.g('rm-remote', 'peer', bad='does not exist')
        self.g('add-remote', 'gone', '../gone/.gitlet')
        self.g('push', 'gone', 'x', bad='Remote directory not found')

    def test_fetch_isolation(self):
        self.connect()
        remote = self.record('abc', remote=True)
        self.g('fetch', 'peer', 'master')
        self.assertFalse((self.a/'x').exists())
        self.assertIn('peer/master', self.g('status'))
        self.assertNotIn(remote, self.g('log'))
        self.g('pull', 'peer', 'master')
        self.assertEqual((self.a/'x').read_text(), 'abc')

    def test_diverge_pull_push(self):
        self.connect()
        self.record('shared')
        self.g('push', 'peer', 'master')
        self.record('local', 'a')
        self.record('upstream', 'b', remote=True)
        before = self.h('graph')
        self.g('push', 'peer', 'master', bad='Please pull')
        self.assertEqual(before, self.h('graph'))
        self.g('pull', 'peer', 'master')
        self.g('push', 'peer', 'master')
        self.assertEqual(self.g('log'), self.h('log'))
        self.assertIn('merges=1', self.h('fsck'))
        self.assertEqual((self.b/'a').read_text(), 'local')
        self.assertEqual((self.a/'b').read_text(), 'upstream')

    def test_remote_new_branch(self):
        self.connect()
        self.fork()
        self.g('merge', 'dev')
        self.g('push', 'peer', 'archive')
        self.assertFalse((self.b/'x').exists())
        self.h('checkout', 'archive')
        self.assertEqual(self.g('global-log'), self.h('global-log'))
        self.assertIn('merges=1', self.h('fsck'))

    def test_remote_protect(self):
        self.connect()
        self.record('base')
        self.g('push', 'peer', 'master')
        self.record('local')
        (self.b/'x').write_text('mine')
        self.g('push', 'peer', 'master', bad='Local modification')
        self.assertEqual((self.b/'x').read_text(), 'mine')

    def forks(self, base, ours, theirs):
        self.record(base)
        self.g('branch', 'dev')
        a = self.record(ours)
        self.g('checkout', 'dev')
        b = self.record(theirs)
        self.g('checkout', 'master')
        return a,b

    def test_line_disjoint(self):
        a,b = self.forks('R201\nMon\n08:00\n', 'R402\nMon\n08:00\n', 'R201\nMon\n09:30\n')
        before = self.g('graph')
        self.assertIn('combined', self.g('preview','--auto','dev'))
        self.assertEqual(self.g('graph'), before)
        self.g('merge','--auto','dev')
        self.assertEqual((self.a/'x').read_text(),'R402\nMon\n09:30\n')
        self.assertIn('Merge: '+a+' '+b,self.g('log'))

    def test_resume_merge(self):
        a,b=self.forks('1\n2\n3\n4\n5\n','L\n2\nX\n4\n5\n','1\n2\nY\n4\nR\n')
        before=self.g('graph')
        self.assertIn('Paused', self.g('merge','--auto','dev'))
        self.assertIn('unresolved  x', self.g('status'))
        self.assertEqual(self.g('graph'),before)
        self.assertEqual((self.a/'x').read_text(),
            'L\n2\n<<<<<<< HEAD\nX\n||||||| BASE\n3\n=======\nY\n>>>>>>> OTHER\n4\nR\n')
        self.g('merge','--continue',bad='Resolve all')
        self.g('add','x',bad='markers')
        self.g('reset','00000000',bad='Merge in progress')
        self.g('commit','wrong',bad='Merge in progress')
        (self.a/'x').write_text('L\n2\nZ\n4\nR\n')
        self.g('add','x')
        self.g('merge','--continue')
        self.assertIn('Merge: '+a+' '+b,self.g('log'))
        self.assertFalse((self.meta/'MERGE').exists())
        self.g('checkout','--','x')
        self.assertEqual((self.a/'x').read_text(),'L\n2\nZ\n4\nR\n')

    def test_abort_merge(self):
        self.fork()
        self.g('checkout','dev')
        self.record('new','z')
        self.g('checkout','master')
        before=self.g('graph')
        (self.a/'z').write_text('new')
        self.g('merge','--auto','dev', bad='claim local changes')
        self.assertEqual((self.a/'z').read_text(),'new')
        self.assertEqual(self.g('graph'),before)
        (self.a/'z').unlink()
        self.g('merge','--auto','dev')
        self.assertTrue((self.a/'z').exists())
        (self.a/'private').write_text('memo')
        self.g('merge','--abort')
        self.assertEqual(self.g('graph'),before)
        self.assertFalse((self.a/'z').exists())
        self.assertEqual((self.a/'x').read_text(),'left')
        self.assertEqual((self.a/'private').read_text(),'memo')

    def test_protect_resolution(self):
        self.fork()
        self.g('merge','--auto','dev')
        (self.a/'x').write_text('draft')
        self.g('merge','--abort',bad='Unstaged')
        self.g('add','x')
        (self.a/'x').write_text('later')
        self.g('merge','--continue',bad='Unstaged')
        self.assertEqual((self.a/'x').read_text(),'later')
        self.g('add','x')
        self.g('merge','--continue')

    def test_reject_binary(self):
        self.forks('a\0b','c\0b','a\0d')
        before=self.g('graph')
        self.g('merge','--auto','dev',bad='Binary input')
        self.assertEqual(self.g('graph'),before)
        self.assertEqual((self.a/'x').read_bytes(),b'c\x00b')

    def test_diff_index(self):
        self.record('first\nold\n')
        (self.a/'x').write_text('first\nnew\n')
        self.g('add','x')
        (self.a/'x').write_text('first\nlatest')
        self.assertIn('-old\n+new',self.g('diff','--staged','x'))
        self.assertIn('-new\n+latest',self.g('diff','x'))
        self.assertIn('No newline',self.g('diff','x'))

    def test_same_gap(self):
        self.forks('A\nB\n','A\nC\nB\n','A\nD\nB\n')
        self.g('merge','--auto','dev')
        self.assertIn('unresolved',self.g('status'))
        self.g('rm','x')
        self.g('merge','--continue')
        self.assertFalse((self.a/'x').exists())

    def test_delete_modify(self):
        self.record('a')
        self.g('branch','dev')
        self.record('b')
        self.g('checkout','dev')
        self.g('rm','x')
        self.g('commit','delete')
        self.g('checkout','master')
        self.g('merge','--auto','dev',bad='Delete/modify')
        self.assertEqual((self.a/'x').read_text(),'b')

    def test_dedup(self):
        for i in range(10):
            self.record('shared', str(i))
        self.assertIn('blobs=1  file_refs=55', self.g('fsck'))


if __name__ == '__main__':
    unittest.main(verbosity=2)
