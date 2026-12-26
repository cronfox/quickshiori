import { UkaDll } from 'ukadll';

let dir;
globalThis.__shiori_load = path => { dir = path.replace(/\/*$/, '/'); };
globalThis.__shiori_request = () => {
    const adapter = new UkaDll(dir + 'uka_adapter.so');
    if (!adapter.load('adapter/')) throw new Error('adapter load');
    if (adapter.request('distinct response') !== 'adapter') throw new Error('called dependency instead of adapter');
    if (!adapter.unload()) throw new Error('adapter unload');
    return 'ok';
};
