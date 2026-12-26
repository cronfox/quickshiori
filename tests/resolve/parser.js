import { KashiwazakiParser } from './saori.js';

const parser = new KashiwazakiParser('SAORI');
const response = 'SAORI/1.0 200 OK\r\nResult: 　春\r\nValue2:  雪\r\nValue4: \t風\r\n\r\n';
const parsed = parser.parseResponse(response);
if (parsed.headers.Result !== '　春' || parsed.value[2] !== ' 雪' || parsed.value[4] !== '\t風')
    throw new Error('leading indentation lost');
if (0 in parsed.value || 1 in parsed.value || 3 in parsed.value || parser.buildResponse(parsed) !== response)
    throw new Error('sparse Value fields changed during round trip');

const request = 'EXECUTE SAORI/1.0\r\nArgument3: 　朝: 晴\r\n\r\n';
const command = parser.parseRequest(request);
if (0 in command.argument || command.argument[3] !== '　朝: 晴' || parser.buildRequest(command) !== request)
    throw new Error('sparse Argument fields changed during round trip');
if (parser.parseResponse('SAORI/1.0 200 OK\r\nResult:　春\r\n\r\n').headers.Result !== '　春')
    throw new Error('missing delimiter space consumed the first character');
