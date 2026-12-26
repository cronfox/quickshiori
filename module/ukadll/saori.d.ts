export type Protocol = 'SHIORI' | 'PLUGIN' | 'HEADLINE' | 'SAORI';
export type Headers = Record<string, string>;
export type Fields = (string | undefined)[];
export interface RequestLine {
    protocol: Protocol;
    version: string;
    method: string;
}
export interface ResponseLine {
    protocol: Protocol;
    version: string;
    statusCode: number;
}
export interface RequestObject {
    requestLine: RequestLine;
    headers: Headers;
    argument?: Fields;
    reference?: Fields;
}
export interface ResponseObject {
    responseLine: ResponseLine;
    headers: Headers;
    value?: Fields;
    reference?: Fields;
    headline?: string[];
}

/** Parses and serializes CRLF-delimited Ukagaka protocol messages.
 * @example new KashiwazakiParser('SAORI').parseResponse('SAORI/1.0 204 No Content\r\n\r\n');
 */
export class KashiwazakiParser {
    /** @param protocol Expected protocol name. */
    constructor(protocol: Protocol);
    readonly protocol: Protocol;
    readonly method: string[];
    readonly protocolVersion: string[];
    /** @param line First request line. @returns Validated method and protocol. */
    parseRequestLine(line: string): RequestLine;
    /** @param text Complete request. @returns Headers and indexed arguments or references. */
    parseRequest(text: string): RequestObject;
    /** @param message Request fields. @returns A terminated protocol request. */
    buildRequest(message: RequestObject): string;
    /** @param line First response line. @returns Protocol and numeric status. */
    parseResponseLine(line: string): ResponseLine;
    /** @param text Complete response. @returns Headers and protocol-specific fields. */
    parseResponse(text: string): ResponseObject;
    /** @param message Response fields. @returns A terminated protocol response. */
    buildResponse(message: ResponseObject): string;
}
