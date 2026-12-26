import { selected, nearest, ancestor } from '@scope/example';
import { selected as subpath } from '@scope/example/lib/entry';
import legacy from 'legacy.js';
import direct from 'direct';
import fallback from 'fallback';

if (selected !== 'import' || subpath !== selected || nearest !== 'nested' || ancestor !== 'root')
    throw new Error('scoped package, import conditions or nested node_modules');
if (legacy !== 'escaped main' || direct !== 'string exports' || fallback !== 'default')
    throw new Error('package entry selection');
try {
    await import('malformed');
    throw new Error('invalid package manifest accepted');
} catch (error) {
    if (!(error instanceof SyntaxError)) throw error;
}

globalThis.__shiori_request = raw => raw === 'test' ? 'ok' : 'unexpected request';
