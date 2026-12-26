import { info, setLevel } from "quickshiori";
import * as std from "qjs:std";
import * as os from "qjs:os";

let directory;
let requests = 0;
let jobs;
let timerPhase = "not fired";

globalThis.__shiori_load = dir => {
    if (dir !== __shiori_dir) throw new Error("load path differs from __shiori_dir");
    directory = dir;
};

globalThis.__shiori_request = raw => {
    switch (raw) {
        case "dir": return directory;
        case "count": return std.sprintf("%d", ++requests);
        case "embedded":
            return std.sprintf("os.signal=%s os.Worker=%s os.ttySetRaw=%s std.exit=%s",
                typeof os.signal, typeof os.Worker, typeof os.ttySetRaw, typeof std.exit);
        case "jobs": return jobs;
        case "timerPhase": return timerPhase;
        case "due":
            // Unlike setTimeout (minimum 1 ms), this timer is already due
            // without sleeping or relying on a clock tick between requests.
            os.sleepAsync(0).then(() => {
                timerPhase = "timer";
                queueMicrotask(() => { timerPhase = "microtask"; });
            });
            return "scheduled";
        case "mute": return setLevel("none");
        case "null": return null;
        case "empty": return "";
        case "undefined": return;
        case "timer":
            os.setTimeout(() => { ++requests; }, 60000);
            return "scheduled";
    }
    if (raw.includes("ID: Jobs")) {
        jobs = "pending";
        queueMicrotask(() => { throw new Error("first microtask failure"); });
        queueMicrotask(() => { throw new Error("second microtask failure"); });
        queueMicrotask(() => { jobs = "finished"; });
        if (raw.includes("ID: JobsThrow")) throw new Error("synchronous hook failure");
        return "synchronous success";
    }
    if (raw.startsWith("log:")) {
        info(raw);
        return "logged";
    }
    if (raw.includes("ID: Throw")) throw new Error("failure\r\nInjected: bad\nSecond: bad\rThird: bad");
    if (raw.includes("ID: Object")) return { toString: () => "not a response" };
    if (raw.includes("ID: Number")) return 42;
    if (raw.includes("ID: Promise")) return Promise.resolve("not synchronous");
    return "返信:" + raw;
};

globalThis.__shiori_unload = () => info("session cleanup");
