import { UkaDll } from "ukadll";
import { sqlite3_db } from "quickjs_sqlite3.dll";
import { Saori } from "./saori-client.js";

const runtime = `${__shiori_dir}/@LIBRARY@`;
let dll = new UkaDll(runtime);
const db = new sqlite3_db(":memory:");

globalThis.__shiori_request = raw => {
    if (raw !== "test") throw new Error("unexpected request");
    dll ??= new UkaDll(runtime);
    if (!dll.unload()) throw new Error("UkaDll unload failed");
    dll = null;

    const client = new Saori(`${__shiori_dir}/@SAORI_NAME@`);
    try {
        const [values, headers] = client.execute("a: b", "三");
        if (headers.Result !== "https://example.org:123/a: b" ||
            values[0] !== "三" || values[1] !== undefined || values[2] !== "two: three") {
            throw new Error("installed SAORI client corrupted the response");
        }
    } finally {
        client.unload();
    }

    const statement = db.prepare("SELECT 'ok'");
    try {
        if (statement.step() !== "row") throw new Error("SQLite query failed");
        return statement.column_value(0);
    } finally {
        statement.finalize();
    }
};

globalThis.__shiori_unload = () => { db.close(); };
