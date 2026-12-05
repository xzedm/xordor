#include "core/InputBuffer.h"

#include <cctype>
#include <string>
#include <unordered_map>

namespace Engine {
namespace {

bool validKey(Key key) {
    const int k = static_cast<int>(key);
    return k >= 0 && k < KeyCount;
}

} // namespace

void InputBuffer::captureFrame(const Input& input) {
    for (int k = 0; k < KeyCount; ++k) {
        const Key key = static_cast<Key>(k);
        down_[static_cast<size_t>(k)] = input.isKeyDown(key);
        if (input.wasKeyPressed(key)) pressed_[static_cast<size_t>(k)] = true; // kept until a step uses it
    }
    for (int b = 0; b < MouseButtonCount; ++b) {
        const auto button = static_cast<MouseButton>(b);
        mouseDown_[static_cast<size_t>(b)] = input.isMouseDown(button);
        if (input.wasMousePressed(button)) mousePressed_[static_cast<size_t>(b)] = true;
    }
    mouseDelta_ += input.mouseDelta();
}

void InputBuffer::consumeStep() {
    pressed_.reset();
    mousePressed_.reset();
    mouseDelta_ = Vec2(0.0f);
}

void InputBuffer::reset() {
    down_.reset();
    mouseDown_.reset();
    consumeStep();
}

bool InputBuffer::down(Key key) const { return validKey(key) && down_[static_cast<size_t>(key)]; }
bool InputBuffer::pressed(Key key) const { return validKey(key) && pressed_[static_cast<size_t>(key)]; }

bool InputBuffer::mouseDown(MouseButton button) const {
    const int b = static_cast<int>(button);
    return b >= 0 && b < MouseButtonCount && mouseDown_[static_cast<size_t>(b)];
}

bool InputBuffer::mousePressed(MouseButton button) const {
    const int b = static_cast<int>(button);
    return b >= 0 && b < MouseButtonCount && mousePressed_[static_cast<size_t>(b)];
}

Key keyFromName(const std::string& name) {
    // Single letters and digits by their character code (GLFW's numbering).
    if (name.size() == 1) {
        const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return static_cast<Key>(c);
    }
    static const std::unordered_map<std::string, Key> names = {
        {"Space", Key::Space}, {"Enter", Key::Enter}, {"Escape", Key::Escape}, {"Tab", Key::Tab},
        {"Backspace", Key::Backspace}, {"Up", Key::Up}, {"Down", Key::Down}, {"Left", Key::Left},
        {"Right", Key::Right}, {"LeftShift", Key::LeftShift}, {"RightShift", Key::RightShift},
        {"LeftControl", Key::LeftControl}, {"RightControl", Key::RightControl}, {"LeftAlt", Key::LeftAlt},
        {"RightAlt", Key::RightAlt}, {"F1", Key::F1}, {"F2", Key::F2}, {"F3", Key::F3}, {"F4", Key::F4},
        {"F5", Key::F5}, {"F6", Key::F6}, {"F7", Key::F7}, {"F8", Key::F8}, {"F9", Key::F9},
        {"F10", Key::F10}, {"F11", Key::F11}, {"F12", Key::F12},
    };
    const auto it = names.find(name);
    return it == names.end() ? Key::Unknown : it->second;
}

} // namespace Engine
