import { UkaDll } from 'ukadll';

let dir;
globalThis.__shiori_load = path => { dir = path.replace(/\/*$/, '/'); };
globalThis.__shiori_request = () => {
    const forced = new UkaDll(dir + 'uka_named.dll');
    if (!forced.load() || forced.request('dir') !== dir || !forced.unload()) throw new Error('forced fallback bypassed');
    try {
        new UkaDll(dir + 'uka_named.so');
    } catch (error) {
        if (error instanceof ReferenceError) return 'ok';
        throw error;
    }
    throw new Error('forced fallback used a direct module');
};
