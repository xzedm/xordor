#pragma once
// The HUD: flat rectangles and text drawn over the 3D view (health bars,
// score, a crosshair, "GAME OVER").
//
// Two parts, split on purpose:
//   HudCanvas    plain data: a list of "draw a rect here, text there". No
//                OpenGL, so scripts (and tests) fill it without a GPU.
//   HudRenderer  turns a canvas into triangles and draws them.
//
// Coordinates are a virtual canvas 720 units tall, with (0, 0) at the
// top-left and y going down (like a web page or an image). Its width follows
// the window's shape (1280 at 16:9). Laying out for 720 means a HUD looks the
// same on a small window and a 4K screen; the renderer scales it.
//
// Text uses stb_easy_font: a tiny public-domain font made of rectangles, no
// font file or texture needed. It's blocky, which suits a learning engine
// (TODO(quality): a proper font atlas with stb_truetype for smooth text).

#include "core/Math.h"
#include "render/GLObject.h"
#include "render/Shader.h"

#include <string>
#include <vector>

namespace Engine {

struct HudCommand {
    enum class Kind { Rect, Text };
    Kind kind = Kind::Rect;
    Vec2 position{0.0f}; // top-left corner, canvas units
    Vec2 size{0.0f};     // rectangles only
    std::string text;    // text only
    float textSize = 24.0f; // line height, canvas units
    Vec4 color{1.0f};    // display colors (like a color picker), alpha 0..1
};

struct HudCanvas {
    static constexpr float Height = 720.0f;
    float width = 1280.0f;
    std::vector<HudCommand> commands;

    void setAspect(float aspect) { width = Height * aspect; }
    void clear() { commands.clear(); }
    void rect(const Vec2& position, const Vec2& size, const Vec4& color);
    void text(const Vec2& position, const std::string& text, float size, const Vec4& color);
    // How wide a string would be at this size (to center or right-align it).
    static float textWidth(const std::string& text, float size);
};

class HudRenderer {
public:
    // Loads assets/shaders/hud.vert / .frag. Throws if they don't compile.
    HudRenderer();

    // Draws the canvas over whatever is in the current framebuffer.
    void draw(const HudCanvas& canvas, int framebufferWidth, int framebufferHeight);

private:
    struct Vertex {
        Vec2 position;
        Vec4 color;
    };
    void addQuad(const Vec2& a, const Vec2& b, const Vec2& c, const Vec2& d, const Vec4& color);
    void addText(const HudCommand& command);

    Shader shader_;
    GLVertexArray vao_;
    GLBuffer vbo_;
    std::vector<Vertex> vertices_; // rebuilt every frame
};

} // namespace Engine
