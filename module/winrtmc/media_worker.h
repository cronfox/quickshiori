/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef MEDIA_WORKER_H
#define MEDIA_WORKER_H

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace media {

struct Metadata {
    std::string title, subtitle, artist, album, album_artist;
    int32_t track_number{}, album_track_count{};
    bool has_thumbnail{};
    std::vector<std::string> genres;
    bool operator==(const Metadata&) const = default;
};

struct Playback {
    std::string_view status = "Unknown", type = "Unknown";
    std::optional<double> rate;
    std::optional<bool> shuffle;
    std::optional<std::string_view> repeat;
    bool play{}, pause{}, stop{}, record{}, next{}, prev{};
    bool fast_forward{}, rewind{}, channel_up{}, channel_down{};
    bool operator==(const Playback&) const = default;
};

struct Timeline {
    double start{}, end{}, min_seek{}, max_seek{}, position{};
    int64_t updated{};
    bool operator==(const Timeline&) const = default;
};

struct Session {
    uint32_t id{};
    bool current{};
    std::string source;
    std::optional<Metadata> metadata;
    std::optional<Playback> playback;
    std::optional<Timeline> timeline;
    bool operator==(const Session&) const = default;
};

using Target = std::variant<std::monostate, uint32_t, std::string>;

enum class Action {
    Play, Pause, Stop, Next, Prev, Toggle, FastForward, Rewind, ChannelUp, ChannelDown,
    Shuffle, Repeat, Rate, Seek
};

enum class RepeatMode { None, Track, List };

struct Command {
    Action action;
    bool shuffle{};
    RepeatMode repeat{};
    double rate{};
    int64_t ticks{};
};

// The VM sees only immutable snapshots and plain data. All COM objects live
// and die on one MTA thread, joined before releasing the JS native module.
class MediaWorker {
public:
    MediaWorker();
    ~MediaWorker();
    std::shared_ptr<const Session> snapshot() const;
    bool take_change();
    bool refresh();
    std::vector<Session> list(bool detailed);
    std::optional<Session> detail(const Target& target);
    bool control(const Target& target, const Command& command);

private:
    struct State;
    std::unique_ptr<State> state;
};

} // namespace media

#endif
