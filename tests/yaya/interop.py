"""Exercise both native host/guest directions against YAYA 600 on Linux."""

import argparse
import ctypes as c
import os
from contextlib import contextmanager
from pathlib import Path
from tempfile import TemporaryDirectory


libc = c.CDLL(None)
libc.strdup.argtypes = [c.c_char_p]
libc.strdup.restype = c.c_void_p
libc.free.argtypes = [c.c_void_p]
libc.free.restype = None


def buffer(text):
    data = text.encode('utf-8')
    ptr = libc.strdup(data)
    if not ptr:
        raise MemoryError
    return ptr, c.c_long(len(data))


@contextmanager
def session(library, root, *, yaya):
    dll = c.CDLL(str(library))
    dll.loadu.argtypes = [c.c_void_p, c.c_long]
    dll.loadu.restype = c.c_int
    dll.request.argtypes = [c.c_void_p, c.POINTER(c.c_long)]
    dll.request.restype = c.c_void_p
    dll.unload.argtypes = []
    dll.unload.restype = c.c_int

    def expect(text, expected):
        ptr, size = buffer(text)
        reply = dll.request(ptr, c.byref(size))
        if not reply:
            raise AssertionError(f'{library}: NULL reply to {text!r}')
        # YAYA 600 POSIX ExecuteRequest frees the input only on early errors.
        # QuickShiori always consumes it. Both transfer the reply to the caller.
        if yaya and reply != ptr:
            libc.free(ptr)
        try:
            if size.value < 0:
                raise AssertionError(f'{library}: negative reply size for {text!r}')
            actual = c.string_at(reply, size.value).decode('utf-8')
        finally:
            libc.free(reply)
        if actual != expected:
            raise AssertionError(f'{library}: {text!r}: expected {expected!r}, got {actual!r}')

    if not dll.loadu(*buffer(str(root) + '/')):
        raise AssertionError(f'{library}: loadu failed in {root}')
    try:
        yield expect
    finally:
        if not dll.unload():
            raise AssertionError(f'{library}: unload failed')


UNLOAD_MARKER = r'''
import { open } from 'qjs:std';
function markUnload(value) {
    const file = open(__shiori_dir + '/unloaded', 'w');
    file.puts(String(value));
    file.close();
}
'''

SAORI = r'''
let count;
globalThis.__shiori_load = () => { count = 0; };
globalThis.__shiori_request = raw => {
    const match = /\r\nArgument0: ([^\r\n]+)\r\n/.exec(raw);
    if (!raw.startsWith('EXECUTE SAORI/1.0\r\n') || !match) throw new Error(raw);
    const result = `${++count}: ${match[1].toUpperCase()}`;
    return `SAORI/1.0 200 OK\r\nCharset: UTF-8\r\nResult: ${result}\r\n\r\n`;
};
globalThis.__shiori_unload = () => markUnload(count);
'''

SHIORI = r'''
import { UkaDll } from 'ukadll';
let yaya, sibling;
globalThis.__shiori_load = dir => {
    const path = dir + '/shell/libaya5.so';
    yaya = new UkaDll(path);
    sibling = new UkaDll(path);
    return yaya.load() && sibling.load();
};
globalThis.__shiori_request = raw => {
    let value;
    if (raw.includes('\r\nID: OnIsolation\r\n')) {
        // The same global must belong to separate YAYA VMs, not the library's default slot.
        yaya.request('qsFactor = 7\nqsFactor');
        sibling.request('qsFactor = 13\nqsFactor');
        const first = yaya.request('qsFactor');
        const second = sibling.request('qsFactor');
        const closed = sibling.unload();
        const remaining = yaya.request('qsFactor * 3');
        value = `${first},${second},${closed},${remaining}`;
    } else {
        const [, n] = /\r\nReference0: (\d+)\r\n/.exec(raw);
        value = yaya.request(`"桜:" + TOSTR(${n} * 7 + STRLEN("日本"))`);
    }
    return `SHIORI/3.0 200 OK\r\nCharset: UTF-8\r\nValue: ${value}\r\n\r\n`;
};
globalThis.__shiori_unload = () => markUnload(yaya.unload());
'''


def check_unload(root, expected):
    marker = root / 'unloaded'
    value = marker.read_text(encoding='utf-8') if marker.exists() else None
    if value != expected:
        raise AssertionError(f'unload hook: expected {expected!r}, got {value!r}')


def yaya_hosts_quickshiori(root, args):
    # lib1.cpp probes the ordinary exports, then resolves quickshiori_saori_*.
    (root / 'quickshiori.dll').symlink_to(args.quickshiori)
    (root / 'libqjs.so').symlink_to(args.qjs)
    (root / 'index.js').write_text(UNLOAD_MARKER + SAORI, encoding='utf-8')
    with session(args.yaya, root, yaya=True) as expect:
        # The default extension encoding is Shift_JIS even in UTF-8 shell mode.
        expect('_c = CHARSETLIB("UTF-8")\nLOADLIB("quickshiori.dll")', '1')
        for argument, result in [('spring 春', '1: SPRING 春'), ('autumn 秋', '2: AUTUMN 秋')]:
            expect('_nl = CHR(13,10)\n'
                   'REQUESTLIB("quickshiori.dll", "EXECUTE SAORI/1.0" + _nl + '
                   '"Charset: UTF-8" + _nl + "SecurityLevel: Local" + _nl + '
                   f'"Argument0: {argument}" + _nl + _nl)',
                   f'SAORI/1.0 200 OK\r\nCharset: UTF-8\r\nResult: {result}\r\n\r\n')
        expect('UNLOADLIB("quickshiori.dll")\n1', '1')
        # Check before YAYA teardown, which would also release loaded libraries.
        check_unload(root, '2')


def quickshiori_hosts_yaya(root, args):
    (root / 'shell').mkdir()
    (root / 'shell/libaya5.so').symlink_to(args.yaya)
    (root / 'ukadll.so').symlink_to(args.ukadll)
    (root / 'index.js').write_text(UNLOAD_MARKER + SHIORI, encoding='utf-8')
    with session(args.quickshiori, root, yaya=False) as expect:
        expect('GET SHIORI/3.0\r\nCharset: UTF-8\r\nID: OnIsolation\r\n\r\n',
               'SHIORI/3.0 200 OK\r\nCharset: UTF-8\r\nValue: 7,13,true,21\r\n\r\n')
        for number, result in [(6, '桜:44'), (12, '桜:86')]:
            expect('GET SHIORI/3.0\r\nCharset: UTF-8\r\nID: OnCalculate\r\n'
                   f'Reference0: {number}\r\n\r\n',
                   f'SHIORI/3.0 200 OK\r\nCharset: UTF-8\r\nValue: {result}\r\n\r\n')
    check_unload(root, 'true')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('host', choices=['yaya', 'quickshiori'])
    for library in ['yaya', 'quickshiori', 'qjs', 'ukadll']:
        parser.add_argument(library, type=lambda path: Path(path).resolve(strict=True))
    args = parser.parse_args()
    os.environ.pop('SAORI_FALLBACK_PATH', None)
    os.environ.pop('SAORI_FALLBACK_ALWAYS', None)
    with TemporaryDirectory(prefix='quickshiori-yaya-') as temp:
        root = Path(temp).resolve() / '相互運用'
        root.mkdir()
        if args.host == 'yaya':
            yaya_hosts_quickshiori(root, args)
        else:
            quickshiori_hosts_yaya(root, args)


if __name__ == '__main__':
    main()
