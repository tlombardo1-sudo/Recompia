# The release's Python inside an Xbox app (an AppContainer). Imported by every interpreter, the workers too.
import os
import sys

if sys.platform == 'win32':
    # Apps may only make named pipes under \\.\pipe\LOCAL\, and multiprocessing talks to its workers through named pipes.
    import multiprocessing.connection as _connection
    _address = _connection.arbitrary_address

    def _app_address(family):
        if family == 'AF_PIPE':
            return r'\\.\pipe\LOCAL\pyc-%d-%s' % (os.getpid(), os.urandom(8).hex())
        return _address(family)

    _connection.arbitrary_address = _app_address

    # Since 3.13 a folder made with mode 0o700 (tempfile) gets an ACL that shuts the app itself out.
    _mkdir = os.mkdir

    def _app_mkdir(path, mode=0o777, *, dir_fd=None):
        _mkdir(path, 0o777 if mode == 0o700 else mode, dir_fd=dir_fd)

    os.mkdir = _app_mkdir
