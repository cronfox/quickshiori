import { UkaDll } from 'ukadll';

let dir;
globalThis.__shiori_load = path => { dir = path.replace(/[\\/]*$/, '/'); };
globalThis.__shiori_request = () => {
    for (const [file, firstDir] of [['uka_multi.dll', '最初/'], ['uka_multi_legacy.dll', 'first/']]) {
        const a = new UkaDll(dir + file);
        const b = new UkaDll(dir + file);
        const c = new UkaDll(dir + file);
        if (a.load('reject')) throw new Error('multi_load accepted zero ID');
        if (!a.load(firstDir) || !b.load('second/')) throw new Error('multi_load failed');
        if (c.load('full/')) throw new Error('multi_load accepted negative ID');
        if (a.request('dir') !== firstDir || b.request('dir') !== 'second/') throw new Error('shared VM');
        if (!a.unload() || b.request('dir') !== 'second/') throw new Error('sibling unload lost state');
        if (!c.load('new/') || c.request('dir') !== 'new/') throw new Error('unload leaked instance');
        if (!b.unload() || !c.unload()) throw new Error('wrong ID passed to multi_unload');
    }
    return 'ok';
};
