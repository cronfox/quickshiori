/** PLUGIN/2.0 entry point compiled into winrtmc_plugin.dll by qjsc. */
import { info, error } from 'quickshiori';
import { MediaSession } from 'winrtmc';

const NO_CONTENT = 'PLUGIN/2.0 204 No Content\r\nCharset: UTF-8\r\n\r\n';
const BAD_REQUEST = 'PLUGIN/2.0 400 Bad Request\r\nCharset: UTF-8\r\n\r\n';
const SERVER_ERROR = 'PLUGIN/2.0 500 Internal Server Error\r\nCharset: UTF-8\r\n\r\n';

let media = null;
let lastInfo = null;

function dispatch(raw) {
    if (!raw.endsWith('\r\n\r\n') || raw.includes('\0')) return BAD_REQUEST;
    const [requestLine, ...headers] = raw.slice(0, -4).split('\r\n');
    if (requestLine !== 'GET PLUGIN/2.0' && requestLine !== 'NOTIFY PLUGIN/2.0') return BAD_REQUEST;
    let id;
    for (const line of headers) {
        const field = /^([^:\s]+):[ \t]*([^\r\n]*)$/.exec(line);
        if (!field) return BAD_REQUEST;
        if (field[1] === 'ID') {
            if (id !== undefined) return BAD_REQUEST;
            id = field[2];
        }
    }
    if (!id) return BAD_REQUEST;
    if (requestLine !== 'GET PLUGIN/2.0' || (id !== 'OnSecondChange' && id !== 'OnMenuExec')) {
        return NO_CONTENT;
    }
    if (!media) return NO_CONTENT;
    media.poll();
    const metadata = media.getMetadata();
    if (!metadata) {
        lastInfo = null;
        return NO_CONTENT;
    }

    // A title can contain line breaks or delimiters, but must stay in Reference0.
    const payload = [metadata.title, metadata.artist, metadata.albumTitle, metadata.albumArtist,
        metadata.genres?.join('|'), metadata.trackNumber, metadata.albumTrackCount]
        .map(value => String(value ?? '').replace(/[\0\x01\r\n]/g, ' ')).join('\x01');
    if (id === 'OnSecondChange') {
        if (payload === lastInfo) return NO_CONTENT;
        lastInfo = payload;
    }
    return 'PLUGIN/2.0 200 OK\r\nCharset: UTF-8\r\nEvent: WinRTMC.MusicChanged\r\n' +
        `EventOption: notify\r\nTarget: __SYSTEM_ALL_GHOST__\r\nReference0: ${payload}\r\n\r\n`;
}

globalThis.__shiori_load = function (dir) {
    lastInfo = null;
    media = null;
    try {
        media = new MediaSession();
        info('WinRTMCPlugin loaded. dir=' + dir);
    } catch (e) {
        error('Failed to create MediaSession: ' + e);
    }
};

globalThis.__shiori_request = function (raw) {
    try {
        return dispatch(raw);
    } catch (e) {
        error('Media request failed: ' + e);
        return SERVER_ERROR;
    }
};

globalThis.__shiori_unload = function () {
    media = null;
    lastInfo = null;
};
