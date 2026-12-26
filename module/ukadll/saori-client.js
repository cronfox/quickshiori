import { UkaDll } from 'ukadll.dll';
import { KashiwazakiParser } from './saori.js';

/** Synchronous UTF-8 SAORI/1.0 client. */
export class Saori {
    constructor(dllPath, basePath) {
        this._parser = new KashiwazakiParser('SAORI');
        this._UkaDll = new UkaDll(dllPath);
        try {
            if (!this._UkaDll.load(basePath)) throw new Error('SAORI initialization failed');
            this._getVersion();
        } catch (error) {
            this._UkaDll.unload();
            throw error;
        }
    }

    _request(method, args) {
        const text = this._parser.buildRequest({
            requestLine: { method, protocol: 'SAORI', version: '1.0' },
            headers: { SecurityLevel: 'Local', Sender: 'QuickShiori', Charset: 'UTF-8' },
            argument: args,
        });
        const reply = this._UkaDll.request(text);
        if (reply === null) throw new Error(`SAORI ${method} returned no response`);
        const response = this._parser.parseResponse(reply);
        const code = response.responseLine.statusCode;
        if (code !== 200 && code !== 204) throw new Error(`SAORI ${method} failed: ${code}`);
        return response;
    }

    _getVersion() {
        return this._request('GET Version', []).value;
    }

    execute(...args) {
        const { value, headers } = this._request('EXECUTE', args);
        return [value, headers];
    }

    unload() {
        if (!this._UkaDll.unload()) throw new Error('SAORI unload failed');
    }
}
