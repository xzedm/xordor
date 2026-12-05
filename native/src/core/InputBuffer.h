#pragma once
// InputBuffer: hands keyboard and mouse input to the fixed update safely.
//
// The problem (Phase 1, "input edges"): gameplay runs in fixed steps, and a
// frame can run zero, one or several of them. "Was Space pressed this frame?"
// asked in a fixed step is wrong both ways: with zero steps the press is
// never seen, with two it's seen twice (a double jump from one tap).
//
// The fix, now for everything: once per frame, captureFrame() adds this
// frame's presses to a buffer. Each fixed step reads the buffer, and
// consumeStep() empties it after the step. A press is seen by exactly one step:
// the next one, even if it comes a frame later. Mouse movement is added up
// the same way, so a script turning a camera sees every pixel exactly once.

#include "core/Input.h"

#include <bitset>
#include <string>

namespace Engine {

class InputBuffer {
public:
    // Once per frame, before the fixed steps.
    void captureFrame(const Input& input);
    // After each fixed step: its presses and mouse movement were used.
    void consumeStep();
    // Drop everything, e.g. when play mode starts or the game loses focus.
    void reset();

    bool down(Key key) const;
    bool pressed(Key key) const; // since the last step
    bool mouseDown(MouseButton button) const;
    bool mousePressed(MouseButton button) const;
    Vec2 mouseDelta() const { return mouseDelta_; }

private:
    std::bitset<KeyCount> down_, pressed_;
    std::bitset<MouseButtonCount> mouseDown_, mousePressed_;
    Vec2 mouseDelta_{0.0f};
};

// "W" -> Key::W, "Space" -> Key::Space, "LeftShift", "Up", "F1"... Used by
// scripts, which name keys as text. Unknown names give Key::Unknown.
Key keyFromName(const std::string& name);

} // namespace Engine
