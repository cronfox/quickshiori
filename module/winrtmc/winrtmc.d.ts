// Type definitions for winrtmc module
// Generated based on quickjs_winrtmc.cpp

declare module 'winrtmc' {

  export interface MediaMetadata {
    title: string;
    subtitle: string;
    artist: string;
    album: string;
    albumTitle: string;
    albumArtist: string;
    trackNumber: number;
    albumTrackCount: number;
    hasThumbnail: boolean;
    genres: string[];
  }

  export interface MediaControls {
    play: boolean;
    pause: boolean;
    stop: boolean;
    record: boolean;
    next: boolean;
    prev: boolean;
    fastForward: boolean;
    rewind: boolean;
    channelUp: boolean;
    channelDown: boolean;
  }

  export interface PlaybackInfo {
    status: "Closed" | "Opened" | "Changing" | "Stopped" | "Playing" | "Paused" | "Unknown";
    type: "Music" | "Video" | "Image" | "Unknown";
    playbackRate?: number | null;
    shuffle?: boolean | null;
    repeatMode?: "None" | "Track" | "List" | null;
    controls: MediaControls;
  }

  export interface TimelineInfo {
    start: number;
    end: number;
    minSeek: number;
    maxSeek: number;
    position: number;
    lastUpdatedTicks: number;
  }

  export interface SessionInfo {
    ready: boolean;
    hasSession: boolean;
    sourceAppUserModelId: string;
  }

  export interface SessionSummary {
    sessionId: number;
    isCurrent: boolean;
    sourceAppUserModelId: string;
  }

  export interface SessionDetail extends SessionSummary {
    metadata: MediaMetadata | null;
    playback: PlaybackInfo | null;
    timeline: TimelineInfo | null;
  }

  export class MediaSession {
    constructor();

    // Properties
    readonly title: string;
    readonly artist: string;
    readonly album: string;
    readonly sourceAppUserModelId: string;
    readonly ready: boolean;
    readonly hasSession: boolean;

    // Information Retrieval
    getMetadata(): MediaMetadata | null;
    getPlaybackInfo(): PlaybackInfo | null;
    getTimelineInfo(): TimelineInfo | null;
    getSessionInfo(): SessionInfo;

    /** Available sessions, or an empty list while the media service is unavailable. */
    getAllSessions(): SessionSummary[];

    getAllSessionsDetailed(): SessionDetail[];

    getSessionDetail(sessionIdOrSource: number | string): SessionDetail | null;

    // Controls report whether the request was dispatched, not eventual playback success.
    play(): boolean;
    pause(): boolean;
    stop(): boolean;
    next(): boolean;
    prev(): boolean;
    togglePlayPause(): boolean;
    fastForward(): boolean;
    rewind(): boolean;
    channelUp(): boolean;
    channelDown(): boolean;
    seek(positionSeconds: number): boolean;
    setPlaybackRate(rate: number): boolean;
    setShuffle(enabled: boolean): boolean;
    setRepeatMode(mode: "None" | "Track" | "List"): boolean;

    // Controls for specific sessions (by ID or Source App ID)
    playSession(sessionIdOrSource: number | string): boolean;
    pauseSession(sessionIdOrSource: number | string): boolean;
    stopSession(sessionIdOrSource: number | string): boolean;
    nextSession(sessionIdOrSource: number | string): boolean;
    prevSession(sessionIdOrSource: number | string): boolean;
    togglePlayPauseSession(sessionIdOrSource: number | string): boolean;
    seekSession(sessionIdOrSource: number | string, positionSeconds: number): boolean;
    setPlaybackRateSession(sessionIdOrSource: number | string, rate: number): boolean;
    setShuffleSession(sessionIdOrSource: number | string, enabled: boolean): boolean;
    setRepeatModeSession(sessionIdOrSource: number | string, mode: "None" | "Track" | "List"): boolean;

    /** Replace the callback for changes to the current session's cached snapshot. */
    onChanged(callback: (this: MediaSession) => void): void;
    /** Request an asynchronous update in addition to the regular one-second snapshots. */
    refresh(): boolean;
    /** Invoke the callback once on this thread if there have been changes since the last poll. */
    poll(): void;
  }
}

declare module 'winrtmc.dll' {
  export * from 'winrtmc';
}