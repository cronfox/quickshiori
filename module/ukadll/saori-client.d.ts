import type { Fields, Headers } from './saori.js';

/** Synchronous UTF-8 SAORI/1.0 client.
 * @example
 * import { Saori } from './saori-client.js';
 * const client = new Saori(path);
 * try { const [values, { Result }] = client.execute('command'); }
 * finally { client.unload(); }
 */
export class Saori {
    /** Opens and checks the module using GET Version.
     * @param dllPath Native module filename.
     * @param basePath Optional initialization directory; defaults to the module's parent.
     */
    constructor(dllPath: string, basePath?: string);
    /** @param args Argument0, Argument1, etc., without line breaks.
     * @returns Indexed ValueN fields and remaining headers, including Result if present.
     */
    execute(...args: string[]): [Fields, Headers];
    /** Releases the native library. Throws on native unload failure. */
    unload(): void;
}
