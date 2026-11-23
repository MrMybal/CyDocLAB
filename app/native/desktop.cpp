#include "workspace.hpp"

#include <SDL3/SDL_main.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <cstdlib>
#include <fstream>
#include <string_view>

namespace app {

void Platform::start(bool capture) {
    SDL_SetMainReady();
    if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
    const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
        (capture ? SDL_WINDOW_HIDDEN : SDL_WindowFlags{0});
    window = SDL_CreateWindow("CyDocLab", 1440, 900, flags);
    if (!window) throw std::runtime_error(SDL_GetError());
    SDL_SetWindowMinimumSize(window, 960, 600);
    renderer = SDL_CreateRenderer(window, capture ? "software" : nullptr);
    if (!renderer) throw std::runtime_error(SDL_GetError());
    if (!capture) SDL_SetRenderVSync(renderer, 1);
    context = ImGui::CreateContext();
    if (!ImGui_ImplSDL3_InitForSDLRenderer(window, renderer)) throw std::runtime_error("Unable to initialize ImGui for SDL.");
    platform_ready = true;
    if (!ImGui_ImplSDLRenderer3_Init(renderer)) throw std::runtime_error("Unable to initialize the ImGui renderer.");
    renderer_ready = true;
}

Platform::~Platform() {
    if (renderer_ready) ImGui_ImplSDLRenderer3_Shutdown();
    if (platform_ready) ImGui_ImplSDL3_Shutdown();
    if (context) ImGui::DestroyContext(context);
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
}

namespace {

// Development captures can show another view with CYDOCLAB_CAPTURE_VIEW (overview, settings, log or a mode key).
void capture_view(Workspace& workspace) {
    const char* value = SDL_getenv("CYDOCLAB_CAPTURE_VIEW");
    if (!value || !*value) return;
    const std::string_view view(value);
    if (view == "settings") workspace.page = Page::settings;
    else if (view == "log") workspace.page = Page::log;
    else if (view == "overview") workspace.page = Page::overview;
    else if (view == "compare") {
        workspace.page = Page::analysis;
        workspace.mode = pdf;
        workspace.comparison.active = true;
    }
    for (int analysis = 0; analysis < mode_count; ++analysis) {
        if (view == mode_info(analysis).key) {
            workspace.page = Page::analysis;
            workspace.mode = analysis;
        }
    }
}

} // namespace

int render(const char* settings, const char* initial, const char* capture, Submit submit, Poll poll, Cancel cancel) {
    const bool smoke = capture && *capture;
    Platform platform;
    platform.start(smoke);
    Workspace workspace{platform, submit, poll, cancel, path(settings)};
    register_translations();
    cydoclab::ui::set_panel_titles(false);
    const auto ini = workspace.settings / "imgui.ini";
    platform.ini_path = ini.u8string();
    ImGui::GetIO().IniFilename = reinterpret_cast<const char*>(platform.ini_path.c_str());
    workspace.load_preferences();
    if (smoke) workspace.preferences.auto_run = true;
    cyui::Config config;
    config.themeKey = workspace.preferences.theme.c_str();
    config.dpiScale = SDL_GetWindowDisplayScale(platform.window);
    if (config.dpiScale <= 0) config.dpiScale = 1;
    cyui::apply(config);
    cyui::loadFonts();
    cyui::setLocale(workspace.preferences.locale.c_str());
    ImGui::GetStyle().FontScaleMain = workspace.preferences.scale;
    if (initial && *initial) workspace.open_document(initial);

    const auto deadline = SDL_GetTicks() + 60000;
    int frames = 0, settled = 0;
    while (true) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return 0;
            if (event.type == SDL_EVENT_DROP_FILE && event.drop.data) workspace.open_document(event.drop.data);
            if (event.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
                const auto scale = SDL_GetWindowDisplayScale(platform.window);
                if (scale > 0) cyui::applyDpi(scale);
                ImGui::GetStyle().FontScaleMain = workspace.preferences.scale;
            }
        }
        workspace.tick();
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        workspace.draw();
        cyui::renderNotifications();
        ImGui::Render();
        const auto color = cyui::vec(cyui::palette().bg0);
        SDL_SetRenderDrawColorFloat(platform.renderer, color.x, color.y, color.z, color.w);
        SDL_RenderClear(platform.renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), platform.renderer);
        if (smoke) {
            const auto idle = ++frames > 5 && !workspace.busy() && !workspace.identifying.valid() && !workspace.pending_auto_run;
            if (idle && settled == 0) {
                bool completed = false;
                std::string reason = workspace.identity ? workspace.identity->error : std::string{};
                for (const auto& slot : workspace.slots) {
                    for (const auto& [key, result] : slot.results) {
                        completed |= result.report != nullptr;
                        if (reason.empty() && !result.error.empty()) reason = result.error;
                    }
                }
                if (!workspace.document.empty() && !completed) {
                    throw std::runtime_error(reason.empty() ? "No analysis completed during the desktop check." : reason);
                }
                capture_view(workspace);
                if (const char* report = SDL_getenv("CYDOCLAB_CAPTURE_REPORT"); report && *report) {
                    std::ofstream output(path(report), std::ios::binary | std::ios::trunc);
                    output << workspace.report_html();
                }
            }
            // A few more frames let the selected view lay out before the capture.
            const auto comparing = workspace.comparison.active &&
                (workspace.comparison.pending.valid() || !workspace.comparison.output);
            if (idle && !comparing && ++settled > 4) {
                const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> image(
                    SDL_RenderReadPixels(platform.renderer, nullptr), SDL_DestroySurface);
                if (!image || !SDL_SaveBMP(image.get(), capture)) throw std::runtime_error(SDL_GetError());
                return 0;
            }
            if (SDL_GetTicks() > deadline) throw std::runtime_error("The analyses did not finish during the desktop check.");
        }
        SDL_RenderPresent(platform.renderer);
        SDL_Delay(smoke ? 10u : 1u);
    }
}

} // namespace app

int cdl_desktop(const char* settings, const char* initial_path, const char* capture,
    app::Submit submit, app::Poll poll, app::Cancel cancel) {
    try {
        return app::render(settings, initial_path, capture, submit, poll, cancel);
    } catch (const std::exception& error) {
        app::set_error(error.what());
        return 1;
    }
}
