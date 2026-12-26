/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <cmath>
#include <exception>
#include <utility>

#include "media_worker.h"
#include "quickjs_winrtmc.h"

namespace {
using namespace media;

// All QuickJS values, including the callback, belong to the VM thread only.
struct MediaSessionData {
    MediaWorker worker;
    JSValue callback = JS_UNDEFINED;
};

struct JsException {};

class Value {
public:
    Value(JSContext* ctx, JSValue value) : ctx(ctx), value(value) {
        if (JS_IsException(value)) throw JsException{};
    }
    Value(const Value&) = delete;
    Value& operator=(const Value&) = delete;
    ~Value() { JS_FreeValue(ctx, value); }
    JSValue get() const { return value; }
    JSValue release() { return std::exchange(value, JS_UNDEFINED); }

    void set(const char* key, JSValue field) {
        if (JS_IsException(field) || JS_DefinePropertyValueStr(ctx, value, key, field, JS_PROP_C_W_E) < 0) {
            throw JsException{};
        }
    }
    void append(uint32_t index, JSValue item) {
        if (JS_IsException(item) || JS_DefinePropertyValueUint32(ctx, value, index, item, JS_PROP_C_W_E) < 0) {
            throw JsException{};
        }
    }

private:
    JSContext* ctx;
    JSValue value;
};

static JSValue text(JSContext* ctx, std::string_view value) {
    return JS_NewStringLen(ctx, value.data(), value.size());
}

static std::string read_string(JSContext* ctx, JSValueConst value) {
    size_t length;
    const char* data = JS_ToCStringLen(ctx, &length, value);
    if (!data) throw JsException{};
    auto free_data = [ctx](const char* p) { JS_FreeCString(ctx, p); };
    std::unique_ptr<const char, decltype(free_data)> owner(data, free_data);
    return std::string(data, length);
}

static JSValue metadata_object(JSContext* ctx, const std::optional<Metadata>& metadata) {
    if (!metadata) return JS_NULL;
    Value obj(ctx, JS_NewObject(ctx));
    obj.set("title", text(ctx, metadata->title));
    obj.set("subtitle", text(ctx, metadata->subtitle));
    obj.set("artist", text(ctx, metadata->artist));
    obj.set("album", text(ctx, metadata->album));
    obj.set("albumTitle", text(ctx, metadata->album));
    obj.set("albumArtist", text(ctx, metadata->album_artist));
    obj.set("trackNumber", JS_NewInt32(ctx, metadata->track_number));
    obj.set("albumTrackCount", JS_NewInt32(ctx, metadata->album_track_count));
    obj.set("hasThumbnail", JS_NewBool(ctx, metadata->has_thumbnail));
    Value genres(ctx, JS_NewArray(ctx));
    uint32_t index = 0;
    for (const auto& genre : metadata->genres) genres.append(index++, text(ctx, genre));
    obj.set("genres", genres.release());
    return obj.release();
}

static JSValue playback_object(JSContext* ctx, const std::optional<Playback>& playback) {
    if (!playback) return JS_NULL;
    Value obj(ctx, JS_NewObject(ctx));
    obj.set("status", text(ctx, playback->status));
    obj.set("type", text(ctx, playback->type));
    obj.set("playbackRate", playback->rate ? JS_NewFloat64(ctx, *playback->rate) : JS_NULL);
    obj.set("shuffle", playback->shuffle ? JS_NewBool(ctx, *playback->shuffle) : JS_NULL);
    obj.set("repeatMode", playback->repeat ? text(ctx, *playback->repeat) : JS_NULL);
    Value controls(ctx, JS_NewObject(ctx));
    controls.set("play", JS_NewBool(ctx, playback->play));
    controls.set("pause", JS_NewBool(ctx, playback->pause));
    controls.set("stop", JS_NewBool(ctx, playback->stop));
    controls.set("record", JS_NewBool(ctx, playback->record));
    controls.set("next", JS_NewBool(ctx, playback->next));
    controls.set("prev", JS_NewBool(ctx, playback->prev));
    controls.set("fastForward", JS_NewBool(ctx, playback->fast_forward));
    controls.set("rewind", JS_NewBool(ctx, playback->rewind));
    controls.set("channelUp", JS_NewBool(ctx, playback->channel_up));
    controls.set("channelDown", JS_NewBool(ctx, playback->channel_down));
    obj.set("controls", controls.release());
    return obj.release();
}

static JSValue timeline_object(JSContext* ctx, const std::optional<Timeline>& timeline) {
    if (!timeline) return JS_NULL;
    Value obj(ctx, JS_NewObject(ctx));
    obj.set("start", JS_NewFloat64(ctx, timeline->start));
    obj.set("end", JS_NewFloat64(ctx, timeline->end));
    obj.set("minSeek", JS_NewFloat64(ctx, timeline->min_seek));
    obj.set("maxSeek", JS_NewFloat64(ctx, timeline->max_seek));
    obj.set("position", JS_NewFloat64(ctx, timeline->position));
    obj.set("lastUpdatedTicks", JS_NewFloat64(ctx, static_cast<double>(timeline->updated)));
    return obj.release();
}

static JSValue session_object(JSContext* ctx, const Session& session, bool detailed) {
    Value obj(ctx, JS_NewObject(ctx));
    obj.set("sessionId", JS_NewUint32(ctx, session.id));
    obj.set("isCurrent", JS_NewBool(ctx, session.current));
    obj.set("sourceAppUserModelId", text(ctx, session.source));
    if (detailed) {
        obj.set("metadata", metadata_object(ctx, session.metadata));
        obj.set("playback", playback_object(ctx, session.playback));
        obj.set("timeline", timeline_object(ctx, session.timeline));
    }
    return obj.release();
}

static Target read_target(JSContext* ctx, JSValueConst arg) {
    if (JS_IsString(arg)) return read_string(ctx, arg);
    if (!JS_IsNumber(arg)) {
        JS_ThrowTypeError(ctx, "Expected a numeric session ID or source application ID string");
        throw JsException{};
    }
    double id;
    if (JS_ToFloat64(ctx, &id, arg) < 0) throw JsException{};
    if (!std::isfinite(id) || id < 0 || id > UINT32_MAX || std::trunc(id) != id) {
        JS_ThrowRangeError(ctx, "Invalid session ID");
        throw JsException{};
    }
    return static_cast<uint32_t>(id);
}

struct Call {
    JSContext* ctx;
    JSValueConst self;
    MediaSessionData& data;
    int argc;
    JSValueConst* argv;
};

template<Action action, bool targeted = false>
static JSValue control(const Call& call) {
    auto* ctx = call.ctx;
    constexpr int argument = targeted ? 1 : 0;
    constexpr bool has_value = action == Action::Rate || action == Action::Seek ||
        action == Action::Shuffle || action == Action::Repeat;
    if (call.argc < argument + has_value) return JS_ThrowTypeError(ctx, "Missing control argument");
    Target target;
    if constexpr (targeted) target = read_target(ctx, call.argv[0]);
    Command command{ action };
    if constexpr (action == Action::Rate || action == Action::Seek) {
        double number;
        if (JS_ToFloat64(ctx, &number, call.argv[argument]) < 0) return JS_EXCEPTION;
        if (!std::isfinite(number)) return JS_ThrowRangeError(ctx, "Expected a finite number");
        if constexpr (action == Action::Rate) {
            if (number <= 0) return JS_ThrowRangeError(ctx, "Playback rate must be positive");
            command.rate = number;
        } else {
            double ticks = number > 0 ? number * 10000000.0 : 0;
            if (ticks >= 0x1p63) return JS_ThrowRangeError(ctx, "Position is too large");
            command.ticks = static_cast<int64_t>(ticks);
        }
    } else if constexpr (action == Action::Shuffle) {
        command.shuffle = JS_ToBool(ctx, call.argv[argument]) != 0;
    } else if constexpr (action == Action::Repeat) {
        auto mode = read_string(ctx, call.argv[argument]);
        if (mode == "None" || mode == "none") command.repeat = RepeatMode::None;
        else if (mode == "Track" || mode == "track") command.repeat = RepeatMode::Track;
        else if (mode == "List" || mode == "list") command.repeat = RepeatMode::List;
        else return JS_ThrowRangeError(ctx, "Repeat mode must be None, Track or List");
    }
    return JS_NewBool(ctx, call.data.worker.control(target, command));
}

template<std::string Metadata::*field>
static JSValue metadata_field(const Call& call) {
    auto snapshot = call.data.worker.snapshot();
    if (!snapshot || !snapshot->metadata) return JS_NewString(call.ctx, "");
    return text(call.ctx, (*snapshot->metadata).*field);
}

static JSValue get_session_info(const Call& call) {
    auto snapshot = call.data.worker.snapshot();
    auto* ctx = call.ctx;
    Value obj(ctx, JS_NewObject(ctx));
    obj.set("ready", JS_NewBool(ctx, !!snapshot));
    obj.set("hasSession", JS_NewBool(ctx, snapshot && snapshot->current));
    obj.set("sourceAppUserModelId", snapshot ? text(ctx, snapshot->source) : JS_NewString(ctx, ""));
    return obj.release();
}

template<bool detailed>
static JSValue list_sessions(const Call& call) {
    Value array(call.ctx, JS_NewArray(call.ctx));
    uint32_t index = 0;
    for (const auto& session : call.data.worker.list(detailed)) {
        array.append(index++, session_object(call.ctx, session, detailed));
    }
    return array.release();
}

static JSValue session_detail(const Call& call) {
    if (!call.argc) return JS_ThrowTypeError(call.ctx, "Expected a session ID or source application ID");
    auto session = call.data.worker.detail(read_target(call.ctx, call.argv[0]));
    return session ? session_object(call.ctx, *session, true) : JS_NULL;
}

static JSValue on_changed(const Call& call) {
    if (!call.argc || !JS_IsFunction(call.ctx, call.argv[0])) {
        return JS_ThrowTypeError(call.ctx, "Callback must be a function");
    }
    JS_FreeValue(call.ctx, std::exchange(call.data.callback, JS_DupValue(call.ctx, call.argv[0])));
    return JS_UNDEFINED;
}

static JSValue poll(const Call& call) {
    if (call.data.worker.take_change() && !JS_IsUndefined(call.data.callback)) {
        // A callback can replace itself. Keep it alive until JS_Call returns,
        // and propagate any exception to the caller of poll().
        Value callback(call.ctx, JS_DupValue(call.ctx, call.data.callback));
        Value result(call.ctx, JS_Call(call.ctx, callback.get(), call.self, 0, nullptr));
    }
    return JS_UNDEFINED;
}

static JSValue get_ready(const Call& call) {
    return JS_NewBool(call.ctx, !!call.data.worker.snapshot());
}

static JSValue has_session(const Call& call) {
    auto snapshot = call.data.worker.snapshot();
    return JS_NewBool(call.ctx, snapshot && snapshot->current);
}

static JSValue source_app(const Call& call) {
    auto snapshot = call.data.worker.snapshot();
    return snapshot ? text(call.ctx, snapshot->source) : JS_NewString(call.ctx, "");
}

static JSValue get_metadata(const Call& call) {
    auto snapshot = call.data.worker.snapshot();
    return snapshot ? metadata_object(call.ctx, snapshot->metadata) : JS_NULL;
}

static JSValue get_playback(const Call& call) {
    auto snapshot = call.data.worker.snapshot();
    return snapshot ? playback_object(call.ctx, snapshot->playback) : JS_NULL;
}

static JSValue get_timeline(const Call& call) {
    auto snapshot = call.data.worker.snapshot();
    return snapshot ? timeline_object(call.ctx, snapshot->timeline) : JS_NULL;
}

static JSValue refresh(const Call& call) {
    return JS_NewBool(call.ctx, call.data.worker.refresh());
}

// QuickJS-NG allocates 16-bit class IDs per runtime. Carry that ID with
// each function, never in a process-wide variable shared by unrelated VMs.
template<JSValue (*method)(const Call&)>
static JSValue invoke(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv, int magic) try {
    auto* data = static_cast<MediaSessionData*>(JS_GetOpaque2(ctx, self, static_cast<uint16_t>(magic)));
    if (!data) return JS_EXCEPTION;
    return method(Call{ ctx, self, *data, argc, argv });
} catch (const JsException&) {
    return JS_EXCEPTION;
} catch (const std::bad_alloc&) {
    return JS_ThrowOutOfMemory(ctx);
} catch (const std::exception& e) {
    return JS_ThrowPlainError(ctx, "MediaSession: %s", e.what());
}

static JSValue construct(JSContext* ctx, JSValueConst target, int, JSValueConst*, int magic) try {
    Value proto(ctx, JS_GetPropertyStr(ctx, target, "prototype"));
    Value obj(ctx, JS_NewObjectProtoClass(ctx, proto.get(), static_cast<uint16_t>(magic)));
    auto data = std::make_unique<MediaSessionData>();
    if (JS_SetOpaque(obj.get(), data.get()) < 0) return JS_ThrowInternalError(ctx, "Invalid MediaSession class");
    data.release();
    return obj.release();
} catch (const JsException&) {
    return JS_EXCEPTION;
} catch (const std::bad_alloc&) {
    return JS_ThrowOutOfMemory(ctx);
} catch (const std::exception& e) {
    return JS_ThrowPlainError(ctx, "Cannot start MediaSession: %s", e.what());
}

static void mark(JSRuntime* rt, JSValueConst obj, JS_MarkFunc* mark_func) {
    auto* data = static_cast<MediaSessionData*>(JS_GetOpaque(obj, JS_GetClassID(obj)));
    if (data) JS_MarkValue(rt, data->callback, mark_func);
}

static void finalize(JSRuntime* rt, JSValue obj) {
    auto* data = static_cast<MediaSessionData*>(JS_GetOpaque(obj, JS_GetClassID(obj)));
    if (data) {
        JS_FreeValueRT(rt, data->callback);
        delete data;
    }
}

struct Method {
    const char* name;
    int arity;
    JSCFunctionMagic* fn;
};

static constexpr Method getters[] = {
    { "title", 0, invoke<metadata_field<&Metadata::title>> },
    { "artist", 0, invoke<metadata_field<&Metadata::artist>> },
    { "album", 0, invoke<metadata_field<&Metadata::album>> },
    { "sourceAppUserModelId", 0, invoke<source_app> },
    { "ready", 0, invoke<get_ready> },
    { "hasSession", 0, invoke<has_session> },
};

static constexpr Method methods[] = {
    { "getMetadata", 0, invoke<get_metadata> },
    { "getPlaybackInfo", 0, invoke<get_playback> },
    { "getTimelineInfo", 0, invoke<get_timeline> },
    { "getSessionInfo", 0, invoke<get_session_info> },
    { "getAllSessions", 0, invoke<list_sessions<false>> },
    { "getAllSessionsDetailed", 0, invoke<list_sessions<true>> },
    { "getSessionDetail", 1, invoke<session_detail> },
    { "play", 0, invoke<control<Action::Play>> },
    { "pause", 0, invoke<control<Action::Pause>> },
    { "stop", 0, invoke<control<Action::Stop>> },
    { "next", 0, invoke<control<Action::Next>> },
    { "prev", 0, invoke<control<Action::Prev>> },
    { "togglePlayPause", 0, invoke<control<Action::Toggle>> },
    { "fastForward", 0, invoke<control<Action::FastForward>> },
    { "rewind", 0, invoke<control<Action::Rewind>> },
    { "channelUp", 0, invoke<control<Action::ChannelUp>> },
    { "channelDown", 0, invoke<control<Action::ChannelDown>> },
    { "seek", 1, invoke<control<Action::Seek>> },
    { "setPlaybackRate", 1, invoke<control<Action::Rate>> },
    { "setShuffle", 1, invoke<control<Action::Shuffle>> },
    { "setRepeatMode", 1, invoke<control<Action::Repeat>> },
    { "playSession", 1, invoke<control<Action::Play, true>> },
    { "pauseSession", 1, invoke<control<Action::Pause, true>> },
    { "stopSession", 1, invoke<control<Action::Stop, true>> },
    { "nextSession", 1, invoke<control<Action::Next, true>> },
    { "prevSession", 1, invoke<control<Action::Prev, true>> },
    { "togglePlayPauseSession", 1, invoke<control<Action::Toggle, true>> },
    { "seekSession", 2, invoke<control<Action::Seek, true>> },
    { "setPlaybackRateSession", 2, invoke<control<Action::Rate, true>> },
    { "setShuffleSession", 2, invoke<control<Action::Shuffle, true>> },
    { "setRepeatModeSession", 2, invoke<control<Action::Repeat, true>> },
    { "onChanged", 1, invoke<on_changed> },
    { "refresh", 0, invoke<refresh> },
    { "poll", 0, invoke<poll> },
};

static int init(JSContext* ctx, JSModuleDef* m) try {
    JSRuntime* rt = JS_GetRuntime(ctx);
    JSClassID id = 0;
    JS_NewClassID(rt, &id);
    JSClassDef definition{ "MediaSession", finalize, mark, nullptr, nullptr };
    if (JS_NewClass(rt, id, &definition) < 0) {
        JS_ThrowInternalError(ctx, "Cannot register MediaSession");
        return -1;
    }
    Value proto(ctx, JS_NewObject(ctx));
    for (const auto& getter : getters) {
        Value fn(ctx, JS_NewCFunctionMagic(ctx, getter.fn, getter.name, 0, JS_CFUNC_generic_magic, id));
        JSAtom atom = JS_NewAtom(ctx, getter.name);
        if (atom == JS_ATOM_NULL) return -1;
        int status = JS_DefinePropertyGetSet(ctx, proto.get(), atom, fn.release(), JS_UNDEFINED, JS_PROP_CONFIGURABLE);
        JS_FreeAtom(ctx, atom);
        if (status < 0) return -1;
    }
    for (const auto& method : methods) {
        Value fn(ctx, JS_NewCFunctionMagic(ctx, method.fn, method.name, method.arity, JS_CFUNC_generic_magic, id));
        if (JS_DefinePropertyValueStr(ctx, proto.get(), method.name, fn.release(),
                JS_PROP_CONFIGURABLE | JS_PROP_WRITABLE) < 0) return -1;
    }
    Value ctor(ctx, JS_NewCFunctionMagic(ctx, construct, "MediaSession", 0, JS_CFUNC_constructor_magic, id));
    if (JS_SetConstructor(ctx, ctor.get(), proto.get()) < 0) return -1;
    JS_SetClassProto(ctx, id, proto.release());
    return JS_SetModuleExport(ctx, m, "MediaSession", ctor.release());
} catch (const JsException&) {
    return -1;
}

static JSModuleDef* create_module(JSContext* ctx, const char* name) {
    JSModuleDef* m = JS_NewCModule(ctx, name, init);
    if (!m || JS_AddModuleExport(ctx, m, "MediaSession") < 0) return nullptr;
    return m;
}
} // namespace

#ifndef QUICKSHIORI_EMBEDDED_WINRTMC
extern "C" __declspec(dllexport) JSModuleDef* js_init_module(JSContext* ctx, const char* name) {
    return create_module(ctx, name);
}
#endif

extern "C" JSModuleDef* js_init_module_winrtmc(JSContext* ctx) {
    return create_module(ctx, "winrtmc");
}
