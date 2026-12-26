import * as os from 'qjs:os';
import * as uka from 'ukadll';
import * as named from 'ukadll.dll';
import * as local from './ukadll.dll';
import { sqlite3_db } from 'quickjs_sqlite3.dll';

if (uka !== named || uka !== local || typeof uka.UkaDll !== 'function')
    throw new Error('native aliases did not resolve to one module');
if (typeof sqlite3_db !== 'function') throw new Error('SQLite import');
if (os.platform === 'linux' && (uka !== await import('ukadll.so') ||
    sqlite3_db !== (await import('./quickjs_sqlite3.so')).sqlite3_db))
    throw new Error('Linux native extensions');

globalThis.__shiori_request = raw => raw === 'test' ? 'ok' : 'unexpected request';
