import { gc } from 'qjs:std';
import { UkaDll } from 'ukadll';
import { KashiwazakiParser } from './saori.js';
import { Saori } from './saori-client.js';

function equal(actual, expected) {
    if (actual !== expected) throw new Error(`expected ${JSON.stringify(expected)}, got ${JSON.stringify(actual)}`);
}

function throws(fn, kind) {
    try {
        fn();
    } catch (error) {
        if (error instanceof kind) return;
        throw error;
    }
    throw new Error(`expected ${kind.name} from ${fn}`);
}

let dir;
globalThis.__shiori_load = path => { dir = path.replace(/[\\/]*$/, '/'); };
globalThis.__shiori_request = () => {
    const path = dir + 'uka_echo.dll';
    const nativeDir = dir.startsWith('/') ? dir : dir.replaceAll('/', '\\');
    const relative = new UkaDll('./uka_echo.dll');
    equal(relative.load(), true);
    equal(relative.request('dir'), relative.request('cwd'));
    equal(relative.unload(), true);
    throws(() => new UkaDll(null), TypeError);
    throws(() => new UkaDll(path + '\0not-a-path'), TypeError);
    throws(() => new UkaDll(dir + 'missing.dll'), ReferenceError);
    throws(() => new UkaDll(dir + 'uka_invalid.dll'), TypeError);
    throws(() => UkaDll.prototype.request.call({}, 'bad receiver'), TypeError);

    const dll = new UkaDll(path);
    throws(() => dll.request('not yet loaded'), ReferenceError);
    throws(() => dll.load('x\0y'), TypeError);
    equal(dll.load('reject'), false);
    throws(() => dll.request('after rejection'), ReferenceError);
    equal(dll.load(), true);
    equal(dll.request('dir'), nativeDir);
    equal(dll.load('ignored'), true);
    equal(dll.request('dir'), nativeDir);
    equal(dll.request('GET Version HEADLINE/2.0\r\n\r\n'), 'execute version');
    equal(dll.request('GET Headline HEADLINE/2.0\r\n\r\n'), 'execute headline');
    const ordinary = 'GET SHIORI/3.0\r\nReference0: GET Headline HEADLINE/2.0\r\n\r\n';
    equal(dll.request(ordinary), ordinary);
    equal(dll.request('active'), '1');
    equal(dll.request('前\0після'), '前\0після');
    equal(dll.request(''), '');
    equal(dll.request('null'), null);
    throws(() => dll.request(), TypeError);
    throws(() => dll.request(null), TypeError);
    throws(() => dll.request('negative'), RangeError);
    throws(() => dll.request('oversize'), RangeError);

    // Keep a second handle alive so unloading the library cannot reset the counters.
    function abandonedInstance() {
        const other = new UkaDll(path);
        equal(other.load('資料/'), true);
        equal(other.request('dir'), '資料/');
        equal(other.request('active'), '2');
        other.cycle = other;
    }
    abandonedInstance();
    gc();
    equal(dll.request('active'), '1');
    equal(dll.request('fail-unload'), 'armed');
    equal(dll.unload(), false);
    equal(dll.unload(), true);
    throws(() => dll.load(), ReferenceError);
    throws(() => dll.request('closed'), ReferenceError);

    const legacy = new UkaDll(dir + 'uka_legacy.dll');
    equal(legacy.load('legacy/'), true);
    equal(legacy.request('dir'), 'legacy/');
    equal(legacy.unload(), true);
    const simple = new UkaDll(dir + 'uka_simple.dll');
    equal(simple.request('stateless'), 'stateless');
    equal(simple.load(), true);
    equal(simple.request('again'), 'again');
    equal(simple.unload(), true);
    const headline = new UkaDll(dir + 'uka_headline.dll');
    const response = headline.request('GET Headline HEADLINE/2.0\r\n\r\n');
    const parsed = new KashiwazakiParser('HEADLINE').parseResponse(response);
    equal(parsed.headers.Charset, 'UTF-8');
    equal(parsed.headline.join('|'), 'one: two|三');
    headline.unload();

    const saori = new Saori(path);
    const [values, headers] = saori.execute('a: b', '三');
    equal(headers.Result, 'https://example.org:123/a: b');
    equal(values[0], '三');
    equal(values[1], undefined);
    equal(values[2], 'two: three');
    throws(() => saori.execute('bad\r\nArgument1: injection'), Error);
    throws(() => saori.execute('null'), Error);
    throws(() => saori.execute('error'), Error);
    saori.unload();
    throws(() => saori.execute('closed'), ReferenceError);
    throws(() => new Saori(path, 'reject'), Error);
    throws(() => new Saori(path, 'wrong-version'), Error);
    const noContent = new Saori(path, 'version-204');
    noContent.unload();

    const parser = new KashiwazakiParser('SAORI');
    const line = 'EXECUTE SAORI/1.0\r\nArgument1: a: b\r\n\r\n';
    equal(parser.buildRequest(parser.parseRequest(line)), line);
    throws(() => parser.buildRequest({ ...parser.parseRequest(line), argument: ['injected\r\nX: bad'] }), Error);
    const reply = 'SAORI/1.0 200 OK\r\nResult: 日本語: value\r\nValue2: extra\r\n\r\n';
    equal(parser.buildResponse(parser.parseResponse(reply)), reply);
    throws(() => parser.parseRequest('EXECUTEX SAORI/1.0\r\n\r\n'), Error);
    throws(() => parser.parseResponse('SAORI/1.0 200 OK\r\nbad\r\n\r\n'), Error);
    throws(() => parser.parseResponse('SHIORI/3.0 200 OK\r\n\r\n'), Error);
    return 'ok';
};
