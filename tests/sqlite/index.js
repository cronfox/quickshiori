import { sqlite3_db } from "quickjs_sqlite3.dll";

function equal(actual, expected, operation) {
    if (actual !== expected) {
        throw new Error(`${operation}: expected ${expected}, got ${actual}`);
    }
}

function expectError(operation, callback, errorType = Error) {
    try {
        callback();
    } catch (error) {
        if (error instanceof errorType) return;
        throw error;
    }
    throw new Error(`${operation} should have thrown`);
}

function testIntegers(db) {
    equal(db.exec("create table ids(id integer primary key)"), true, "create rowid table");
    const insert = db.prepare("insert into ids values (?1) returning id");
    for (const [input, expected] of [
        [-9223372036854775808n, -9223372036854775808n],
        [-9007199254740992n, -9007199254740992n],
        [-9007199254740991n, -9007199254740991],
        [9007199254740991n, 9007199254740991],
        [9007199254740992n, 9007199254740992n],
        [9007199254740993n, 9007199254740993n],
        [9223372036854775807n, 9223372036854775807n],
    ]) {
        equal(insert.bind(1, input), 0, `bind ${input}`);
        equal(insert.step(), "row", "insert returning");
        equal(insert.column_value(0), expected, `read ${input}`);
        equal(insert.step(), "done", "finish insert");
        equal(db.last_insert_rowid(), expected, `last rowid ${input}`);
        equal(insert.reset(), true, "reuse insert");
    }
    insert.finalize();

    const query = db.prepare("select ?1, typeof(?1), ?2");
    equal(query.bind(1, 4294967297), 0, "bind safe integer Number");
    equal(query.bind(2, -1.25), 0, "bind fractional Number");
    for (const value of [-9223372036854775809n, 9223372036854775808n, 18446744073709551617n]) {
        expectError(`out-of-range BigInt ${value}`, () => query.bind(1, value), RangeError);
    }
    expectError("wrapped binding index", () => query.bind(4294967297, 0), RangeError);
    equal(query.step(), "row", "read preserved binding");
    expectError("fractional column index", () => query.column_value(0.5), RangeError);
    equal(query.column_value(0), 4294967297, "failed bind leaves original value");
    equal(query.column_value(1), "integer", "safe integer Number retains SQLite type");
    equal(query.column_value(2), -1.25, "fractional Number retains precision");
    query.finalize();
}

globalThis.__shiori_request = function () {
    expectError("open a directory", () => new sqlite3_db("."));
    const db = new sqlite3_db(":memory:");
    testIntegers(db);
    equal(db.exec("create table events(id integer primary key, name text, note, data blob)"), true, "create");
    const insert = db.prepare("insert into events values(?1, :name, ?, ?)");
    equal(insert.bind_parameter_count(), 4, "parameter count");
    equal(insert.bind_parameter_name(3), null, "anonymous parameter");
    equal(insert.bind_parameter_index(":name"), 2, "named parameter");
    equal(insert.bind(1, 4294967297n), 0, "bind rowid");
    equal(insert.bind(2, "猫\0しおり"), 0, "bind UTF-8");
    equal(insert.bind(3, null), 0, "bind NULL");
    const bytes = new Uint8Array([0, 128, 255]);
    equal(insert.bind(4, bytes.buffer), 0, "bind blob");
    bytes.fill(7);
    equal(insert.step(), "done", "write");
    equal(db.last_insert_rowid(), 4294967297, "64-bit rowid");
    equal(insert.reset(), true, "reset");
    equal(insert.step(), null, "duplicate rowid");
    equal(insert.reset(), false, "previous constraint violation");
    equal(insert.clear_bindings(), true, "clear");
    equal(insert.bind(4, new ArrayBuffer(0)), 0, "empty blob");
    equal(insert.step(), "done", "repeat write");
    equal(insert.finalize(), true, "finish writing");
    expectError("use after finalize", () => insert.step());

    const query = db.prepare("select name, note, data, sqrt(6.25) from events order by id");
    equal(query.column_name(9), null, "unknown column");
    expectError("invalid column index", () => query.column_text({ valueOf: () => query.finalize() }));
    equal(query.step(), "row", "first result");
    equal(query.column_name(0), "name", "column name");
    equal(query.column_value(0), "猫\0しおり", "read UTF-8");
    equal(query.column_text(0), "猫\0しおり", "read text");
    equal(query.column_value(1), null, "read NULL");
    equal(query.column_text(1), null, "NULL as text");
    const blob = query.column_value(2);
    equal(query.column_value(3), 2.5, "math extension");
    equal(query.step(), "row", "second result");
    equal(query.column_value(0), null, "cleared text");
    equal(query.column_value(2).byteLength, 0, "read empty blob");
    equal(query.finalize(), true, "finish reading before end");
    equal(new Uint8Array(blob).join(), "0,128,255", "independent blob copy");
    equal(db.exec("drop table events"), true, "finalize releases read lock");
    equal(db.prepare("select * from events"), null, "prepare missing table");
    if (!db.errmsg().includes("events")) throw new Error(db.errmsg());
    equal(db.exec("not sql"), false, "invalid SQL");
    equal(db.exec("create virtual table docs using fts5(body)"), true, "FTS5");
    const pending = db.prepare("select 1");
    db.close();
    expectError("use after close", () => db.exec("select 1"));
    equal(pending.step(), "row", "pending statement retains its connection");
    equal(pending.finalize(), true, "release closed connection");
    return "ok";
};
