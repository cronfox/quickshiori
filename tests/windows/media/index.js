import { gc } from 'qjs:std';
import { MediaSession } from 'winrtmc.dll';

function throws(type, action) {
    try {
        action();
    } catch (error) {
        if (error instanceof type) return;
        throw error;
    }
    throw new Error(`expected ${type.name}`);
}

function newSession() {
    const media = new MediaSession();
    media.onChanged(() => { throw new Error('replaced callback'); });
    // The callback cycle requires GC or VM teardown to release the worker.
    media.onChanged(() => media.getSessionInfo());
    return media;
}

globalThis.__shiori_request = function () {
    // Drain each worker before creating the next, without unloading winrtmc.dll.
    // COM may shut down and invalidate cached activation factories each time.
    for (let i = 0; i < 4; i++) {
        const { ready, hasSession, sourceAppUserModelId } = newSession().getSessionInfo();
        if (!ready && (hasSession || sourceAppUserModelId !== '')) {
            throw new Error('session state survived apartment shutdown');
        }
        gc();
    }
    const media = newSession();
    throws(TypeError, () => MediaSession.prototype.getMetadata.call({}));
    throws(TypeError, () => Reflect.get(MediaSession.prototype, 'title', {}));
    throws(TypeError, () => media.onChanged(null));
    throws(TypeError, () => media.getSessionDetail({}));
    throws(RangeError, () => media.getSessionDetail(2 ** 32));
    throws(RangeError, () => media.seekSession('nonexistent', Infinity));
    throws(RangeError, () => media.setPlaybackRateSession('nonexistent', NaN));
    throws(RangeError, () => media.setRepeatModeSession('nonexistent', 'Track\0extra'));
    if (media.getSessionDetail('') !== null || !Array.isArray(media.getAllSessions())) {
        throw new Error('session lookup contract');
    }
    const info = media.getSessionInfo();
    if (typeof info.ready !== 'boolean' || typeof info.hasSession !== 'boolean' ||
        (!info.hasSession && info.sourceAppUserModelId !== '')) throw new Error('incoherent snapshot');
    for (const { metadata } of [...media.getAllSessionsDetailed(), { metadata: media.getMetadata() }]) {
        if (metadata !== null && (!Array.isArray(metadata.genres) ||
            !Number.isInteger(metadata.albumTrackCount) || metadata.album !== metadata.albumTitle)) {
            throw new Error('incomplete metadata');
        }
    }
    media.poll();
    media.refresh();
    for (let i = 0; i < 8; i++) newSession();
    return 'ok';
};
