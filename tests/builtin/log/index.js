import { log, debug, info, warn, error, setFileOutput, setLevel } from 'quickshiori';

globalThis.__shiori_request = function (request) {
    if (request !== 'test') throw new Error('unexpected request');
    debug('builtin-hidden: below info');
    setLevel('WARN');
    info('builtin-hidden: below warn');
    setLevel('error');
    warn('builtin-hidden: below error');
    setLevel('none');
    error('builtin-hidden: disabled');
    log('none', 'builtin-hidden: none is not a message severity');
    setLevel('debug');
    if (setFileOutput(false) !== true) throw new Error('file output was off by default');
    error('builtin-hidden: file disabled');
    if (setFileOutput(true) !== false) throw new Error('file output was not disabled');
    try {
        info('builtin-hidden: partial', { toString() { throw new Error('stop'); } });
    } catch (e) {
        if (e.message !== 'stop') throw e;
    }
    log('DEBUG', 'builtin-visible', { toString() { return '伺か'; } }, 42);
    return 'ok';
};
