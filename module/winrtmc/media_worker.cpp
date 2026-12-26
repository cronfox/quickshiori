/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <windows.h>
#include <chrono>
#include <condition_variable>
#include <future>
#include <mutex>
#include <thread>
#include <utility>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#include "media_worker.h"

namespace media {
using namespace std::chrono_literals;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Media;
using namespace winrt::Windows::Media::Control;
using Manager = GlobalSystemMediaTransportControlsSessionManager;
using ManagerStatics = IGlobalSystemMediaTransportControlsSessionManagerStatics;
using Source = GlobalSystemMediaTransportControlsSession;
using Clock = std::chrono::steady_clock;

static std::string_view status_name(GlobalSystemMediaTransportControlsSessionPlaybackStatus status) {
    using Status = GlobalSystemMediaTransportControlsSessionPlaybackStatus;
    switch (status) {
    case Status::Closed: return "Closed";
    case Status::Opened: return "Opened";
    case Status::Changing: return "Changing";
    case Status::Stopped: return "Stopped";
    case Status::Playing: return "Playing";
    case Status::Paused: return "Paused";
    default: return "Unknown";
    }
}

static std::optional<Playback> read_playback(const Source& session) {
    auto info = session.GetPlaybackInfo();
    if (!info) return std::nullopt;
    Playback result;
    result.status = status_name(info.PlaybackStatus());
    if (auto type = info.PlaybackType()) {
        switch (type.Value()) {
        case MediaPlaybackType::Music: result.type = "Music"; break;
        case MediaPlaybackType::Video: result.type = "Video"; break;
        case MediaPlaybackType::Image: result.type = "Image"; break;
        default: break;
        }
    }
    if (auto rate = info.PlaybackRate()) result.rate = rate.Value();
    if (auto shuffle = info.IsShuffleActive()) result.shuffle = shuffle.Value();
    if (auto repeat = info.AutoRepeatMode()) {
        switch (repeat.Value()) {
        case MediaPlaybackAutoRepeatMode::None: result.repeat = "None"; break;
        case MediaPlaybackAutoRepeatMode::Track: result.repeat = "Track"; break;
        case MediaPlaybackAutoRepeatMode::List: result.repeat = "List"; break;
        default: break;
        }
    }
    if (auto controls = info.Controls()) {
        result.play = controls.IsPlayEnabled();
        result.pause = controls.IsPauseEnabled();
        result.stop = controls.IsStopEnabled();
        result.record = controls.IsRecordEnabled();
        result.next = controls.IsNextEnabled();
        result.prev = controls.IsPreviousEnabled();
        result.fast_forward = controls.IsFastForwardEnabled();
        result.rewind = controls.IsRewindEnabled();
        result.channel_up = controls.IsChannelUpEnabled();
        result.channel_down = controls.IsChannelDownEnabled();
    }
    return result;
}

static std::optional<Timeline> read_timeline(const Source& session) {
    auto info = session.GetTimelineProperties();
    if (!info) return std::nullopt;
    auto seconds = [](TimeSpan time) { return std::chrono::duration<double>(time).count(); };
    return Timeline{ seconds(info.StartTime()), seconds(info.EndTime()), seconds(info.MinSeekTime()),
        seconds(info.MaxSeekTime()), seconds(info.Position()), info.LastUpdatedTime().time_since_epoch().count() };
}

static Source resolve(const Manager& manager, const Target& target, uint32_t& index) {
    if (std::holds_alternative<std::monostate>(target)) return manager.GetCurrentSession();
    auto sessions = manager.GetSessions();
    if (!sessions) return nullptr;
    if (auto id = std::get_if<uint32_t>(&target)) {
        index = *id;
        if (index < sessions.Size()) return sessions.GetAt(index);
    } else {
        const auto& source = std::get<std::string>(target);
        if (source.empty()) return nullptr;
        for (const auto& session : sessions) {
            if (session && winrt::to_string(session.SourceAppUserModelId()) == source) return session;
            ++index;
        }
    }
    return nullptr;
}

static IAsyncOperation<bool> send_command(const Source& session, const Command& cmd) {
    switch (cmd.action) {
    case Action::Play: return session.TryPlayAsync();
    case Action::Pause: return session.TryPauseAsync();
    case Action::Stop: return session.TryStopAsync();
    case Action::Next: return session.TrySkipNextAsync();
    case Action::Prev: return session.TrySkipPreviousAsync();
    case Action::Toggle: return session.TryTogglePlayPauseAsync();
    case Action::FastForward: return session.TryFastForwardAsync();
    case Action::Rewind: return session.TryRewindAsync();
    case Action::ChannelUp: return session.TryChangeChannelUpAsync();
    case Action::ChannelDown: return session.TryChangeChannelDownAsync();
    case Action::Shuffle: return session.TryChangeShuffleActiveAsync(cmd.shuffle);
    case Action::Rate: return session.TryChangePlaybackRateAsync(cmd.rate);
    case Action::Seek: return session.TryChangePlaybackPositionAsync(cmd.ticks);
    case Action::Repeat:
        return session.TryChangeAutoRepeatModeAsync(cmd.repeat == RepeatMode::Track ? MediaPlaybackAutoRepeatMode::Track :
            cmd.repeat == RepeatMode::List ? MediaPlaybackAutoRepeatMode::List : MediaPlaybackAutoRepeatMode::None);
    }
    return nullptr;
}

struct MediaWorker::State {
    std::mutex mutex;
    std::condition_variable wake;
    bool stopping = false;
    bool refresh = false;
    bool changed = false;
    std::shared_ptr<const Session> latest;
    std::packaged_task<void(const Manager&)> query;
    std::thread worker{ [this] { run(); } };

    ~State() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        wake.notify_one();
        worker.join();
    }

    void dispatch_query(const Manager& manager, std::unique_lock<std::mutex>& lock) {
        auto task = std::move(query);
        lock.unlock();
        task(manager);
        lock.lock();
    }

    // C++/WinRT's .get() can wait indefinitely and installs a completion
    // delegate in our DLL. Check status on the MTA instead: even a slow or
    // shutting-down player cannot retain a callback into an unloaded module.
    template<class T>
    T await_result(const IAsyncOperation<T>& operation, Clock::time_point deadline = Clock::time_point::max(),
                   const Manager* dispatch_manager = nullptr) {
        if (!operation) return nullptr;
        while (operation.Status() == AsyncStatus::Started) {
            std::unique_lock lock(mutex);
            wake.wait_for(lock, 10ms, [&] { return stopping || (dispatch_manager && query.valid()); });
            if (stopping || Clock::now() >= deadline) {
                lock.unlock();
                operation.Cancel();
                return nullptr;
            }
            // Only the background snapshot passes a manager. Explicit detail
            // queries can await metadata too, but never recursively dispatch.
            if (dispatch_manager && query.valid()) dispatch_query(*dispatch_manager, lock);
        }
        if (operation.Status() != AsyncStatus::Completed) return nullptr;
        return operation.GetResults();
    }

    std::optional<Metadata> read_metadata(const Source& session, const Manager* dispatch_manager) {
        auto props = await_result(session.TryGetMediaPropertiesAsync(), Clock::now() + 3s, dispatch_manager);
        if (!props) return std::nullopt;
        Metadata result;
        result.title = winrt::to_string(props.Title());
        result.subtitle = winrt::to_string(props.Subtitle());
        result.artist = winrt::to_string(props.Artist());
        result.album = winrt::to_string(props.AlbumTitle());
        result.album_artist = winrt::to_string(props.AlbumArtist());
        result.track_number = props.TrackNumber();
        result.album_track_count = props.AlbumTrackCount();
        result.has_thumbnail = !!props.Thumbnail();
        if (auto genres = props.Genres()) {
            for (const auto& genre : genres) result.genres.emplace_back(winrt::to_string(genre));
        }
        return result;
    }

    Session describe(const Source& session, uint32_t id, bool current, bool detailed,
                     const Manager* dispatch_manager = nullptr) {
        Session result;
        result.id = id;
        result.current = current;
        result.source = winrt::to_string(session.SourceAppUserModelId());
        if (detailed) {
            // Players may expose any subset. Do not reuse stale fields from a
            // previous snapshot or lose playback when metadata is unavailable.
            try { result.metadata = read_metadata(session, dispatch_manager); }
            catch (const winrt::hresult_error&) { result.metadata.reset(); }
            try { result.playback = read_playback(session); }
            catch (const winrt::hresult_error&) { result.playback.reset(); }
            try { result.timeline = read_timeline(session); }
            catch (const winrt::hresult_error&) { result.timeline.reset(); }
        }
        return result;
    }

    void update(const Manager& manager) {
        Session snapshot;
        try {
            if (auto session = manager.GetCurrentSession()) snapshot = describe(session, 0, true, true, &manager);
        } catch (const winrt::hresult_error&) {
            // A session may have disappeared between lookup and inspection.
            snapshot = {};
        }
        std::lock_guard lock(mutex);
        if (!latest || *latest != snapshot) {
            if (latest) changed = true;
            latest = std::make_shared<Session>(std::move(snapshot));
        }
    }

    void serve(const Manager& manager) {
        // Coalesce changes at the plugin's OnSecondChange cadence. No WinRT
        // event handler can race a session switch or outlive the finalizer.
        for (;;) {
            update(manager);
            auto deadline = Clock::now() + 1s;
            std::unique_lock lock(mutex);
            while (wake.wait_until(lock, deadline, [this] { return stopping || refresh || query.valid(); })) {
                if (stopping) return;
                if (!query.valid()) break;
                dispatch_query(manager, lock);
            }
            refresh = false;
        }
    }

    void run() {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            struct Apartment { ~Apartment() { winrt::uninit_apartment(); } } apartment;
            // The class-based overload caches factories past COM shutdown.
            // Activate by name and release the factory before uninitializing.
            auto factory = winrt::get_activation_factory<ManagerStatics>(winrt::name_of<Manager>());
            if (auto manager = await_result(factory.RequestAsync())) serve(manager);
        } catch (const winrt::hresult_error&) {
            // Windows without the media service or permission: ready stays false.
        } catch (const std::exception& e) {
            OutputDebugStringA(e.what());
        }
        std::lock_guard lock(mutex);
        latest.reset();
        query = {}; // Unblock a waiting caller if the worker failed.
    }

    // The VM serializes entry. Only list/detail lookups and dispatching a
    // command require a round trip; cached getters and refresh never wait on IPC.
    template<class F>
    auto call(F fn) {
        using Result = decltype(fn(std::declval<const Manager&>()));
        Result result{};
        std::unique_lock lock(mutex);
        if (!latest) return result;
        query = std::packaged_task<void(const Manager&)>([&](const Manager& manager) {
            try { result = fn(manager); }
            catch (const winrt::hresult_error&) { result = {}; }
        });
        auto done = query.get_future();
        lock.unlock();
        wake.notify_one();
        done.get();
        return result;
    }
};

MediaWorker::MediaWorker() : state(std::make_unique<State>()) {}
MediaWorker::~MediaWorker() = default;

std::shared_ptr<const Session> MediaWorker::snapshot() const {
    std::lock_guard lock(state->mutex);
    return state->latest;
}

bool MediaWorker::take_change() {
    std::lock_guard lock(state->mutex);
    return std::exchange(state->changed, false);
}

bool MediaWorker::refresh() {
    std::lock_guard lock(state->mutex);
    if (!state->latest || !state->latest->current) return false;
    state->refresh = true;
    state->wake.notify_one();
    return true;
}

std::vector<Session> MediaWorker::list(bool detailed) {
    return state->call([&](const Manager& manager) {
        std::vector<Session> result;
        auto current = manager.GetCurrentSession();
        if (auto sessions = manager.GetSessions()) {
            result.reserve(sessions.Size());
            uint32_t id = 0;
            for (const auto& session : sessions) {
                if (session) result.push_back(state->describe(session, id, session == current, detailed));
                ++id;
            }
        }
        return result;
    });
}

std::optional<Session> MediaWorker::detail(const Target& target) {
    return state->call([&](const Manager& manager) -> std::optional<Session> {
        uint32_t index = 0;
        auto session = resolve(manager, target, index);
        if (!session) return std::nullopt;
        return state->describe(session, index, session == manager.GetCurrentSession(), true);
    });
}

bool MediaWorker::control(const Target& target, const Command& command) {
    return state->call([&](const Manager& manager) {
        uint32_t index = 0;
        auto session = resolve(manager, target, index);
        if (!session) return false;
        auto operation = send_command(session, command);
        if (!operation) return false;
        auto status = operation.Status();
        return status == AsyncStatus::Started || (status == AsyncStatus::Completed && operation.GetResults());
    });
}

} // namespace media
