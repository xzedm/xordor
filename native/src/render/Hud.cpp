#include "render/Hud.h"

#include "core/Paths.h"
#include "render/GLCheck.h"

#include <glad/gl.h>

// stb_easy_font is header-only with every function static: nothing to
// compile separately. It builds text out of small rectangles.
#include <stb_easy_font.h>

#include <cstddef>
#include <initializer_list>
#include <stdexcept>

namespace Engine {
namespace {

// stb_easy_font's glyphs sit in a line about 12 units tall at scale 1.
constexpr float FontLineHeight = 12.0f;

Shader loadHudShader() {
    std::string error;
    auto shader = Shader::fromFiles(assetPath("shaders/hud"), &error);
    if (!shader) throw std::runtime_error(error);
    return std::move(*shader);
}

GLuint makeBuffer() {
    GLuint id = 0;
    glGenBuffers(1, &id);
    return id;
}
GLuint makeVertexArray() {
    GLuint id = 0;
    glGenVertexArrays(1, &id);
    return id;
}

} // namespace

// ---------------------------------------------------------------- HudCanvas

void HudCanvas::rect(const Vec2& position, const Vec2& size, const Vec4& color) {
    commands.push_back({HudCommand::Kind::Rect, position, size, {}, 0.0f, color});
}

void HudCanvas::text(const Vec2& position, const std::string& value, float size, const Vec4& color) {
    commands.push_back({HudCommand::Kind::Text, position, Vec2(0.0f), value, size, color});
}

float HudCanvas::textWidth(const std::string& text, float size) {
    std::string copy = text; // the old C API takes a non-const char*
    return static_cast<float>(stb_easy_font_width(copy.data())) * size / FontLineHeight;
}

// ---------------------------------------------------------------- HudRenderer

HudRenderer::HudRenderer() : shader_(loadHudShader()), vao_(makeVertexArray()), vbo_(makeBuffer()) {
    glBindVertexArray(vao_.id());
    glBindBuffer(GL_ARRAY_BUFFER, vbo_.id());
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, position)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, color)));
    glBindVertexArray(0);
}

void HudRenderer::addQuad(const Vec2& a, const Vec2& b, const Vec2& c, const Vec2& d, const Vec4& color) {
    // Two triangles. The HUD turns face culling off, so the winding doesn't matter here.
    for (const Vec2& p : {a, b, c, a, c, d}) vertices_.push_back({p, color});
}

void HudRenderer::addText(const HudCommand& command) {
    // stb_easy_font writes 4 vertices (x, y, z, rgba bytes = 16 bytes) per
    // rectangle; ~270 bytes per character is its recommended room.
    std::string text = command.text;
    std::vector<unsigned char> buffer(text.size() * 300 + 64);
    const int quads = stb_easy_font_print(0.0f, 0.0f, text.data(), nullptr, buffer.data(), static_cast<int>(buffer.size()));
    const float scale = command.textSize / FontLineHeight;
    const auto corner = [&](int quad, int vertex) {
        const float* v = reinterpret_cast<const float*>(buffer.data() + (static_cast<size_t>(quad) * 4 + static_cast<size_t>(vertex)) * 16);
        return command.position + Vec2(v[0], v[1]) * scale;
    };
    for (int q = 0; q < quads; ++q) {
        addQuad(corner(q, 0), corner(q, 1), corner(q, 2), corner(q, 3), command.color);
    }
}

void HudRenderer::draw(const HudCanvas& canvas, int framebufferWidth, int framebufferHeight) {
    if (canvas.commands.empty() || framebufferWidth <= 0 || framebufferHeight <= 0) return;
    vertices_.clear();
    for (const HudCommand& c : canvas.commands) {
        if (c.kind == HudCommand::Kind::Rect) {
            const Vec2 p = c.position, s = c.size;
            addQuad(p, p + Vec2(s.x, 0.0f), p + s, p + Vec2(0.0f, s.y), c.color);
        } else {
            addText(c);
        }
    }

    // A 2D overlay: no depth test (always on top), no culling, and alpha
    // blending so a half-transparent panel shows the scene through it.
    glViewport(0, 0, framebufferWidth, framebufferHeight);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // Rebuilt every frame: a HUD is a few hundred vertices.
    // TODO(performance): keep the buffer and only re-upload when the canvas changes.
    glBindVertexArray(vao_.id());
    glBindBuffer(GL_ARRAY_BUFFER, vbo_.id());
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices_.size() * sizeof(Vertex)), vertices_.data(), GL_STREAM_DRAW);
    shader_.use();
    shader_.set("uCanvas", Vec2(canvas.width, HudCanvas::Height));
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices_.size()));
    glBindVertexArray(0);

    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    XE_GL_CHECK("drawing the HUD");
}

} // namespace Engine
