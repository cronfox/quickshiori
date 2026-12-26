import { UkaDll } from 'ukadll.dll';

let dir;
globalThis.__shiori_load = path => { dir = path.replace(/\/*$/, '/'); };
globalThis.__shiori_request = () => {
    // A valid direct library wins over the fallback even if it has only request().
    const direct = new UkaDll(dir + 'uka_named.dll');
    if (direct.request('direct') !== 'direct') throw new Error('direct library bypassed');
    direct.unload();
    // The fallback receives the original ghost path, not the fallback search directory.
    const missing = new UkaDll(dir + '辞書\\uka_named.dll');
    if (!missing.load() || missing.request('dir') !== dir + '辞書/') throw new Error('fallback load directory');
    if (missing.request('native\0応答') !== 'native\0応答' || !missing.unload()) throw new Error('lost instance ID');
    const named = new UkaDll(dir + 'uka_named.so');
    if (!named.load() || named.request('dir') !== dir || !named.unload()) throw new Error('direct prefixed ABI');
    // YAYA's POSIX ownership rule: a distinct successful response leaves the input to the caller.
    const retained = new UkaDll(dir + 'uka_retained.so');
    for (const input of ['separate', 'alias', 'null']) {
        if (retained.request(input) !== (input === 'null' ? null : input)) throw new Error('YAYA request ownership');
    }
    retained.unload();
    return 'ok';
};
