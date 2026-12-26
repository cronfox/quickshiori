import { getenv } from 'qjs:std';
import { isRunning, readFMO, readFMORaw } from 'ukafmo.dll';

const id = 'ssp_fmo_header_00004468_000f0dea';
const expected = `${id}.name\x01テスト\r\n${id}.sakura.surface\x014\r\n` +
    `${id}.__proto__\x01literal\r\n${id}.id\x01ignored\r\nmalformed\r\n`;

globalThis.__shiori_request = function () {
    const raw = readFMORaw();
    const ghosts = readFMO();
    if (!isRunning()) throw new Error('baseware mutex missing');
    switch (getenv('QS_FMO_CASE')) {
        case 'unicode':
            if (raw !== expected || ghosts.length !== 1 || ghosts[0].id !== id ||
                ghosts[0].name !== 'テスト' || ghosts[0]['sakura.surface'] !== '4' ||
                ghosts[0].__proto__ !== 'literal') throw new Error('wrong FMO text or fields');
            break;
        case 'busy':
        case 'overflow':
        case 'truncated':
            if (raw !== `${id}.name\x01Legacy\r\n` || ghosts.length !== 1 ||
                ghosts[0].name !== 'Legacy') throw new Error('missing ANSI fallback');
            break;
        case 'invalid':
            if (raw !== null || ghosts.length !== 0) throw new Error('read outside mapping');
            break;
        default: throw new Error('unknown FMO fixture');
    }
    return 'ok';
};
