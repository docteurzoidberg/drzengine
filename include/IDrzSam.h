#pragma once

#include <string>

namespace drz {

/**
 * @brief IDrzSam: interface for DrzSam platform libraries (text-to-speech).
 *
 * The engine only defines the contract; the implementation (SAM + an audio
 * backend, a null voice, ...) is provided by the app and registered with
 * DrzSam::Set(). Say() queues a sentence and returns without waiting for it
 * to be played; IsSpeaking() and GetLevel() let the UI follow the playback
 * (lip-sync, busy indicator).
 */
class IDrzSam
{
  public:
    virtual ~IDrzSam() = default;

    /// Queue `text` for playback. False when it could not be synthesised.
    virtual bool Say(std::string text) = 0;

    /// True while queued speech is still being played.
    virtual bool IsSpeaking() { return false; }

    /// Level of the voice being played right now, 0 (silence) to 1. Meant to
    /// drive a mouth: sampled once per frame, already latency-compensated by
    /// the implementation when it can.
    virtual float GetLevel() { return 0.0f; }
};

} // namespace
