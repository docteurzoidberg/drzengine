#pragma once

#include <cstdint>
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

    /// Text of the sentence being spoken, or kept current by Hold(); empty
    /// when idle. Lets a subtitle show exactly what the voice is saying
    /// instead of keeping a queue of its own.
    virtual std::string GetCurrentText() { return ""; }

    /// Incremented each time a sentence starts playing, 0 before the first.
    /// Distinguishes two consecutive identical sentences.
    virtual uint32_t GetUtteranceId() { return 0; }

    /// While true the voice finishes the current sentence but does not move
    /// on to the next one: GetCurrentText() keeps returning it and the queue
    /// waits. A subtitle holds until its text has been typed out and read.
    /// Call it every frame: a hold is a lease, and an implementation may let
    /// it lapse when it stops being renewed (the holder's page went away).
    virtual void Hold(bool hold) {}
};

} // namespace
