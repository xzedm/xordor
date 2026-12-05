// The Xordor game player: runs a scene the way a finished game would. No
// editor, no free camera: the scene's own camera, scripts and physics.
//
//   game                                  plays assets/scenes/arena.scene.json (the shooter)
//   game scenes/other.scene.json          plays another scene
//   game --frames 600 --screenshot a.png  automated run (for checks)
//
// Keys the player itself handles: R restarts the scene, F12 saves a
// screenshot, Esc quits. Everything else is up to the scene's scripts.
//
// Scripts draw the HUD (render/Hud.h) and aim with the mouse: each frame
// this program tells the runtime where the cursor points into the world.

#include "assets/AssetManager.h"
#include "assets/AssetRegistry.h"
#include "assets/SceneSerializer.h"
#include "core/Application.h"
#include "core/Log.h"
#include "core/Paths.h"
#include "core/Screenshot.h"
#include "render/ForwardRenderer.h"
#include "render/Hud.h"
#include "scene/SceneRenderer.h"
#include "scripting/GameRuntime.h"

#include <cstdlib>
#include <exception>
#include <memory>
#include <string>

using namespace Engine;

namespace {

struct Options {
    std::string scenePath = "scenes/arena.scene.json";
    long long frames = 0;
    std::string screenshotPath;
    bool vsync = true;
};

class GameApp final : public Application {
public:
    GameApp(ApplicationSettings settings, Options options)
        : Application(std::move(settings)), options_(std::move(options)), registry_(assetDirectory()), serializer_(&registry_) {}

protected:
    void onStart() override {
        renderer_ = std::make_unique<ForwardRenderer>();
        sceneRenderer_ = std::make_unique<SceneRenderer>(*renderer_);
        hudRenderer_ = std::make_unique<HudRenderer>();
        const IVec2 fb = window().framebufferSize();
        renderer_->setViewport(fb.x, fb.y);
        registry_.scan();
        assets_ = std::make_unique<AssetManager>(registry_);
        if (!restart()) {
            throw std::runtime_error("could not load " + options_.scenePath);
        }
    }

    void onBeginFrame(double frameSeconds) override {
        // Where the mouse points, through the scene's camera, for aiming.
        const IVec2 win = window().windowSize();
        const IVec2 fb = window().framebufferSize();
        const float aspect = fb.y > 0 ? static_cast<float>(fb.x) / static_cast<float>(fb.y) : 1.0f;
        runtime_->hud().setAspect(aspect);
        const Entity camera = scene_.primaryCamera();
        ScriptPointer pointer;
        if (!camera.isNull()) {
            pointer = makePointer(input().mousePosition(), Vec2(0.0f), Vec2(win), cameraViewFor(scene_, camera, aspect),
                                  runtime_->hud().width);
        }
        runtime_->setPointer(pointer);
        runtime_->frame(input(), frameSeconds);
    }

    void onFixedUpdate(double dt) override {
        runtime_->fixedStep(static_cast<float>(dt));
    }

    void onUpdate(double frameSeconds) override {
        if (input().wasKeyPressed(Key::Escape)) quit();
        if (input().wasKeyPressed(Key::R) || runtime_->takeRestartRequest()) restart();
        if (input().wasKeyPressed(Key::F12)) screenshotRequested_ = true;
        titleTimer_ += frameSeconds;
        if (titleTimer_ > 0.25) {
            titleTimer_ = 0.0;
            window().setTitle("Xordor  |  " + (runtime_->status().empty() ? options_.scenePath : runtime_->status()));
        }
    }

    void onRender(double alpha) override {
        const IVec2 fb = window().framebufferSize();
        if (fb.x == 0 || fb.y == 0) return;
        sceneRenderer_->render(scene_, *assets_, static_cast<float>(fb.x) / static_cast<float>(fb.y), static_cast<float>(alpha));
        hudRenderer_->draw(runtime_->hud(), fb.x, fb.y);
        const bool lastFrame = options_.frames > 0 && stats().frame + 1 == options_.frames;
        if (screenshotRequested_ || (lastFrame && !options_.screenshotPath.empty())) {
            saveScreenshot(options_.screenshotPath.empty() ? "screenshot.png" : options_.screenshotPath, fb.x, fb.y);
            screenshotRequested_ = false;
        }
    }

    void onFramebufferResize(int width, int height) override {
        if (renderer_) renderer_->setViewport(width, height);
    }

private:
    // Loads the scene file afresh and starts a new runtime on it: scripts
    // start over, coins come back.
    bool restart() {
        std::string error;
        Scene loaded;
        if (!serializer_.load(registry_.root() + "/" + options_.scenePath, loaded, &error)) {
            ENGINE_ERROR("Could not load ", options_.scenePath, ": ", error);
            return false;
        }
        runtime_.reset(); // the old runtime refers to the old scene: drop it first
        scene_ = std::move(loaded);
        runtime_ = std::make_unique<GameRuntime>(scene_, registry_, serializer_);
        ENGINE_INFO("Playing ", options_.scenePath, " (", scene_.entityCount(), " entities). R restarts, Esc quits.");
        return true;
    }

    Options options_;
    AssetRegistry registry_;
    SceneSerializer serializer_;
    Scene scene_;
    // Destroyed before the window (see Application): GPU objects in here.
    std::unique_ptr<ForwardRenderer> renderer_;
    std::unique_ptr<SceneRenderer> sceneRenderer_;
    std::unique_ptr<HudRenderer> hudRenderer_;
    std::unique_ptr<AssetManager> assets_;
    std::unique_ptr<GameRuntime> runtime_;
    bool screenshotRequested_ = false;
    double titleTimer_ = 0.0;
};

} // namespace

int main(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool hasValue = i + 1 < argc;
        if (arg == "--frames" && hasValue) {
            options.frames = std::atoll(argv[++i]);
        } else if (arg == "--screenshot" && hasValue) {
            options.screenshotPath = argv[++i];
        } else if (arg == "--no-vsync") {
            options.vsync = false;
        } else if (!arg.empty() && arg[0] != '-') {
            options.scenePath = arg;
        } else {
            ENGINE_ERROR("Unknown option ", arg, ". Usage: game [scene.scene.json] [--frames N --screenshot FILE.png] [--no-vsync]");
            return 2;
        }
    }
    try {
        ApplicationSettings settings;
        settings.window.title = "Xordor";
        settings.window.vsync = options.vsync;
        settings.maxFrames = options.frames;
        settings.logFile = "game.log";
        GameApp app(settings, options);
        return app.run();
    } catch (const std::exception& error) {
        ENGINE_ERROR("Fatal: ", error.what());
        return 1;
    }
}
