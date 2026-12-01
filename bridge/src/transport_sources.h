// Connects Transport to the active audio source.

#pragma once

#include "source_manager.h"
#include "transport.h"

namespace bridge {

inline TransportBackend source_transport_backend(SourceManager& sources) {
    TransportBackend backend;
    backend.source_id = [&sources] { return std::string(sources.active_source_id()); };
    backend.is_playing = [&sources] { return sources.is_playing(); };
    backend.position_ms = [&sources] { return sources.current_position_ms(); };
    backend.restart = [&sources] {
        const bool ok = sources.restart_current_track();
        sources.publish_source_states();
        return ok;
    };
    backend.next = [&sources] {
        const bool ok = sources.next_track();
        sources.publish_source_states();
        return ok;
    };
    backend.previous = [&sources] {
        const bool ok = sources.previous_track();
        sources.publish_source_states();
        return ok;
    };
    backend.pause = [&sources] {
        sources.pause_at_audio_boundary();
        sources.publish_source_states();
    };
    backend.resume = [&sources] {
        sources.resume_rewound(0);
        sources.publish_source_states();
    };
    backend.receives_media_keys = [&sources] { return sources.receives_media_keys(); };
    return backend;
}

}  // namespace bridge
