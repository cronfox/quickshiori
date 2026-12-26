import * as std from 'std';
import * as canonicalStd from 'qjs:std';
import * as os from 'os';
import * as canonicalOs from 'qjs:os';
import { info } from 'quickshiori';
import * as root from './shared';
import { relative, bare, childUrl } from './日本語';
import message from './日本語/中文.json' with { type: 'json' };
import text from './data.txt' with { type: 'text' };
import bytes from './bytes.txt' with { type: 'bytes' };

if (std !== canonicalStd || os !== canonicalOs || typeof info !== 'function')
    throw new Error('builtin aliases');
if (!import.meta.main || !childUrl.endsWith('/日本語/index.mjs'))
    throw new Error('module metadata');
const absolute = await import(`${__shiori_dir}/日本語/../shared.js`);
if (root !== relative || root !== bare || root !== absolute || root.value !== '共享')
    throw new Error('one module evaluated under different paths');
if (message.greeting !== '你好' || text.trim() !== 'こんにちは' ||
    !(bytes instanceof Uint8Array) || bytes[0] !== 65 || bytes[1] !== 66)
    throw new Error('import attributes');
try {
    await import('cwd-only');
    throw new Error('imported a file from the process working directory');
} catch (error) {
    if (!(error instanceof ReferenceError)) throw error;
}

globalThis.__shiori_request = raw => raw === 'test' ? 'ok' : 'unexpected request';
