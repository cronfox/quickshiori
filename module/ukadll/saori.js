const methods = {
    SHIORI: [
        'GET Version', 'GET Sentence', 'GET Word', 'GET Status', 'TEACH', 'GET String',
        'NOTIFY OwnerGhostName', 'NOTIFY OtherGhostName', 'TRANSLATE Sentence', 'GET', 'NOTIFY',
    ],
    SAORI: ['GET Version', 'EXECUTE'],
    PLUGIN: ['GET', 'NOTIFY'],
    HEADLINE: ['GET Version', 'GET Headline'],
};
const versions = {
    SHIORI: ['3.0', '2.0', '2.2', '2.3', '2.4', '2.5', '2.6'],
    SAORI: ['1.0'],
    PLUGIN: ['2.0'],
    HEADLINE: ['2.0'],
};
const status = {
    200: 'OK', 204: 'No Content', 400: 'Bad Request', 500: 'Internal Server Error',
};
const shioriStatus = { ...status, 311: 'Not Enough', 312: 'Advice' };

function parseMessage(text, parser, request) {
    if (typeof text !== 'string' || !text.endsWith('\r\n\r\n')) throw new Error('Incomplete protocol message');
    const lines = text.slice(0, -4).split('\r\n');
    const message = request
        ? { requestLine: parser.parseRequestLine(lines[0]) }
        : { responseLine: parser.parseResponseLine(lines[0]) };
    message.headers = Object.create(null);
    let indexed;
    if (parser.protocol === 'SAORI') {
        indexed = request ? /^Argument(\d+)$/ : /^Value(\d+)$/;
        message[request ? 'argument' : 'value'] = [];
    } else if (parser.protocol === 'HEADLINE') {
        if (!request) message.headline = [];
    } else {
        indexed = /^Reference(\d+)$/;
        message.reference = [];
    }
    for (let i = 1; i < lines.length; ++i) {
        const line = lines[i];
        const colon = line.indexOf(':');
        if (colon <= 0 || /[\r\n]/.test(line)) throw new Error('Invalid header');
        const key = line.slice(0, colon).trim();
        // Only the single ASCII space in ": " belongs to the delimiter.
        const value = line.slice(colon + (line[colon + 1] === ' ' ? 2 : 1));
        if (!key) throw new Error('Empty header name');
        const match = indexed?.exec(key);
        if (match) {
            const index = Number(match[1]);
            if (index >= 0xffffffff) throw new RangeError('Header index out of range');
            (message.reference ?? message.argument ?? message.value)[index] = value;
        } else if (message.headline && key === 'Headline') {
            message.headline.push(value);
        } else {
            message.headers[key] = value;
        }
    }
    return message;
}

function buildMessage(firstLine, message, protocol, request) {
    let text = firstLine + '\r\n';
    function append(key, value) {
        const field = String(value);
        if (!key || /[:\r\n]/.test(key) || /[\r\n]/.test(field)) throw new Error('Invalid header');
        text += `${key}: ${field}\r\n`;
    }
    for (const [key, value] of Object.entries(message.headers)) append(key, value);
    let prefix, values;
    if (protocol === 'SAORI') {
        prefix = request ? 'Argument' : 'Value';
        values = request ? message.argument : message.value;
    } else if (protocol === 'HEADLINE') {
        prefix = 'Headline';
        if (!request) values = message.headline;
    } else {
        prefix = 'Reference';
        values = message.reference;
    }
    // Only emit actual entries. Sparse ValueN and ReferenceN sequences are valid.
    if (values) {
        for (const index of Object.keys(values)) {
            append(prefix === 'Headline' ? prefix : prefix + index, values[index]);
        }
    }
    return text + '\r\n';
}

export class KashiwazakiParser {
    constructor(protocol) {
        if (!Object.hasOwn(methods, protocol)) throw new Error('Invalid protocol');
        this.protocol = protocol;
        this.method = methods[protocol];
        this.protocolVersion = versions[protocol];
    }

    parseRequestLine(line) {
        const split = line.lastIndexOf(' ');
        const method = line.slice(0, split);
        const protocol = this.protocol;
        const version = this.protocolVersion.find(v => line.slice(split + 1) === `${protocol}/${v}`);
        if (!version || !this.method.includes(method)) throw new Error('Invalid request line');
        return { method, protocol, version };
    }

    parseRequest(text) {
        return parseMessage(text, this, true);
    }

    buildRequest(message) {
        const { method, protocol, version } = message.requestLine;
        if (protocol !== this.protocol || !this.protocolVersion.includes(version) || !this.method.includes(method)) {
            throw new Error('Invalid request line');
        }
        return buildMessage(`${method} ${protocol}/${version}`, message, protocol, true);
    }

    parseResponseLine(line) {
        const match = /^([^/]+)\/(\S+) (\d{3}) (.+)$/.exec(line);
        const codes = this.protocol === 'SHIORI' ? shioriStatus : status;
        if (!match || match[1] !== this.protocol || !this.protocolVersion.includes(match[2]) ||
            codes[match[3]] !== match[4]) throw new Error('Invalid response line');
        return { protocol: this.protocol, version: match[2], statusCode: Number(match[3]) };
    }

    parseResponse(text) {
        return parseMessage(text, this, false);
    }

    buildResponse(message) {
        const { protocol, version, statusCode } = message.responseLine;
        const codes = this.protocol === 'SHIORI' ? shioriStatus : status;
        if (protocol !== this.protocol || !this.protocolVersion.includes(version) || !Object.hasOwn(codes, statusCode)) {
            throw new Error('Invalid response line');
        }
        return buildMessage(`${protocol}/${version} ${statusCode} ${codes[statusCode]}`, message, protocol, false);
    }
}
