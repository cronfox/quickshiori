declare module 'ukadll' {
    /** A native SHIORI, SAORI, PLUGIN or HEADLINE module.
     * @example
     * const dll = new UkaDll(path);
     * try {
     *     if (dll.load()) dll.request('GET Version SAORI/1.0\r\nCharset: UTF-8\r\n\r\n');
     * } finally { dll.unload(); }
     */
    export class UkaDll {
        /** Opens a native library. On Linux, also supports YAYA's SAORI_FALLBACK_PATH.
         * @param dllPath UTF-8 file path, preferably absolute.
         */
        constructor(dllPath: string);
        /** Initializes the module once, preferring loadu over load.
         * @param basePath Directory passed to the module; defaults to the requested file's parent.
         * @returns Whether initialization succeeded. Always true for stateless libraries.
         */
        load(basePath?: string): boolean;
        /** Sends a UTF-8 protocol message via request or HEADLINE execute.
         * Call load first unless the module is stateless.
         * @param rawRequest Complete request, including the terminating blank line.
         * @returns The UTF-8 response, or null for a native null response.
         */
        request(rawRequest: string): string | null;
        /** Closes the native handle permanently. Safe to repeat.
         * @returns Whether the module reported successful cleanup.
         */
        unload(): boolean;
    }
}

declare module 'ukadll.dll' { export * from 'ukadll'; }
declare module 'ukadll.so' { export * from 'ukadll'; }
