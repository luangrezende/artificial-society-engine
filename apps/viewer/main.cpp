#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#endif

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <nlohmann/json.hpp>

#include "ase/genesis_host.hpp"
#include "ase/host.hpp"
#include "genesis_viewer.hpp"
#include "viewer.hpp"

namespace {

constexpr const char* kUsage =
    "usage: ase-viewer [--config file.json] [--load society.snap] [--step ticks] [--select id] [--compare id,id,...]\n"
    "                  [--view world|population|genealogy|social|cognition|culture|politics|institutions|economy|technology|\n"
    "                          history|experiments|performance|compare]\n"
    "                  [--tab summary|brain|mind|personality|beliefs|memory|relations|family|goals|knowledge|economy|decisions|\n"
    "                         life|technical] [--timeline] [--weather clear|cloudy|rain|snow|fog]\n"
    "                  [--zoom metres]\n"
    "       ase-viewer --genesis [--config file.json] [--load lab.json] [--seed N] [--set key=value]... [--step ticks]\n"
    "                  [--select id] [--tab summary|beliefs|evidence|models|life|relations|personality] [--view 2d|3d]\n"
    "                  [--speed slow|normal|fast|max]\n";

struct Launch {
    std::unique_ptr<ase::Host> host;
    std::string notice;
};

Launch launch(const std::filesystem::path& config, const std::optional<std::filesystem::path>& snapshot) {
    ase::HostOptions opts;
    opts.config = config;
    opts.snapshot = snapshot;
    try {
        return {std::make_unique<ase::Host>(opts), {}};
    } catch (const std::exception& e) {
        const std::string why = e.what();
        if (!why.starts_with("inference backend unavailable") || config.empty()) throw;
        // Start the same world without a model rather than not at all; the notice says so on screen.
        std::ifstream f(config);
        auto j = nlohmann::json::parse(f, nullptr, true, true);
        j["cognition"]["mode"] = "baseline";
        opts.config_json = j.dump();
        return {std::make_unique<ase::Host>(opts),
                "O servidor do modelo não respondeu (" + why +
                    "). A vila roda só com regras, sem LLM. Ligue o servidor, escolha Quem decide em Configurações e construa um mundo novo."};
    }
}

// The viewer has no console on Windows, so startup errors go to a message box there.
void fail(const std::string& message) {
#ifdef _WIN32
    MessageBoxA(nullptr, message.c_str(), "Artificial Society Engine", MB_ICONERROR | MB_OK);
#else
    std::fprintf(stderr, "error: %s\n", message.c_str());
#endif
}

}  // namespace

int main(int argc, char** argv) {
    std::filesystem::path config = std::filesystem::exists("config/default.json") ? "config/default.json" : "";
    std::optional<std::filesystem::path> snapshot;
    ase::viewer::OpenAt open;
    std::uint64_t step = 0;
    bool genesis = false;
    std::string speed;
    ase::GenesisOptions genesis_opts;
    bool config_given = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        if (a == "--genesis") genesis = true;
        else if (a == "--speed" && i + 1 < argc) speed = argv[++i];
        else if (a == "--set" && i + 1 < argc) genesis_opts.sets.emplace_back(argv[++i]);
        else if (a == "--seed" && i + 1 < argc) genesis_opts.seed = std::strtoull(argv[++i], nullptr, 10);
        else if (a == "--config" && i + 1 < argc) {
            config = argv[++i];
            config_given = true;
        }
        else if (a == "--load" && i + 1 < argc) snapshot = argv[++i];
        else if (a == "--step" && i + 1 < argc) step = std::strtoull(argv[++i], nullptr, 10);
        else if (a == "--select" && i + 1 < argc) open.select = std::atoi(argv[++i]);
        else if (a == "--compare" && i + 1 < argc) {
            for (std::string_view ids = argv[++i]; !ids.empty();) {
                const auto comma = ids.find(',');
                open.compare.push_back(std::atoi(std::string(ids.substr(0, comma)).c_str()));
                ids = comma == std::string_view::npos ? std::string_view() : ids.substr(comma + 1);
            }
        } else if (a == "--view" && i + 1 < argc) open.view = argv[++i];
        else if (a == "--tab" && i + 1 < argc) open.tab = argv[++i];
        else if (a == "--timeline") open.timeline = true;
        else if (a == "--weather" && i + 1 < argc) open.weather = argv[++i];
        else if (a == "--zoom" && i + 1 < argc) open.zoom = static_cast<float>(std::atof(argv[++i]));
        else {
            std::fputs(kUsage, stderr);
            return a == "--help" || a == "-h" ? 0 : 2;
        }
    }

    Launch l;
    std::unique_ptr<ase::GenesisHost> lab;
    try {
        if (genesis) {
            if (snapshot) genesis_opts.load = snapshot;
            else genesis_opts.config = config_given ? config : std::filesystem::path("config/genesis-first-ten.json");
            if (!genesis_opts.load && !std::filesystem::exists(genesis_opts.config)) genesis_opts.config.clear();
            lab = std::make_unique<ase::GenesisHost>(genesis_opts);
        } else {
            l = launch(config, snapshot);
        }
    } catch (const std::exception& e) {
        fail(e.what());
        return 1;
    }

    glfwSetErrorCallback([](int code, const char* desc) { std::fprintf(stderr, "glfw %d: %s\n", code, desc); });
    if (!glfwInit()) {
        fail("could not initialise the window system");
        return 1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    const float scale = ImGui_ImplGlfw_GetContentScaleForMonitor(glfwGetPrimaryMonitor());
    GLFWwindow* window = glfwCreateWindow(static_cast<int>(1440 * scale), static_cast<int>(900 * scale), "Artificial Society Engine",
                                          nullptr, nullptr);
    if (!window) {
        fail("could not open an OpenGL 3 window");
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsLight();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowBorderSize = 0;
    style.ChildBorderSize = 0;
    style.PopupBorderSize = 1;
    style.FrameBorderSize = 0;
    style.WindowPadding = ImVec2(16, 16);
    style.FramePadding = ImVec2(14, 13.5f);
    style.SelectableTextAlign = ImVec2(0, 0.5f);
    style.ItemSpacing = ImVec2(8, 8);
    style.FrameRounding = 12;
    style.PopupRounding = 12;
    style.GrabRounding = 10;
    style.ScrollbarRounding = 10;
    style.ScrollbarSize = 10;
    style.TabRounding = 8;
    auto rgb = [](unsigned h, float a = 1.0f) {
        return ImVec4(static_cast<float>((h >> 16) & 0xFF) / 255, static_cast<float>((h >> 8) & 0xFF) / 255,
                      static_cast<float>(h & 0xFF) / 255, a);
    };
    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = rgb(0x17211C);
    c[ImGuiCol_TextDisabled] = rgb(0x8A9891);
    c[ImGuiCol_WindowBg] = rgb(0xE4EAE6);
    c[ImGuiCol_ChildBg] = rgb(0xFFFFFF, 0);
    c[ImGuiCol_PopupBg] = rgb(0xFFFFFF);
    c[ImGuiCol_FrameBg] = rgb(0xFFFFFF);
    c[ImGuiCol_FrameBgHovered] = rgb(0xFFFFFF);
    c[ImGuiCol_FrameBgActive] = rgb(0xFFFFFF);
    c[ImGuiCol_CheckMark] = rgb(0x1F6FEB);
    c[ImGuiCol_SliderGrab] = rgb(0x1F6FEB);
    c[ImGuiCol_SliderGrabActive] = rgb(0x1656BD);
    c[ImGuiCol_Button] = rgb(0xEEF2EF);
    c[ImGuiCol_ButtonHovered] = rgb(0xE2E8E4);
    c[ImGuiCol_ButtonActive] = rgb(0xD5DDD8);
    c[ImGuiCol_Header] = rgb(0xEAF1FE);
    c[ImGuiCol_HeaderHovered] = rgb(0xEEF2EF);
    c[ImGuiCol_HeaderActive] = rgb(0xDCE8FD);
    c[ImGuiCol_Separator] = rgb(0xE1E7E3);
    c[ImGuiCol_ScrollbarBg] = rgb(0xFFFFFF, 0);
    c[ImGuiCol_ScrollbarGrab] = rgb(0xC9D3CD);
    c[ImGuiCol_ScrollbarGrabHovered] = rgb(0xB4C0B9);
    c[ImGuiCol_ScrollbarGrabActive] = rgb(0x9DAAA2);
    c[ImGuiCol_TableRowBg] = rgb(0xFFFFFF, 0);
    c[ImGuiCol_TableBorderLight] = rgb(0xE1E7E3);
    c[ImGuiCol_ModalWindowDimBg] = rgb(0x17211C, 0.28f);
    c[ImGuiCol_NavCursor] = rgb(0x1F6FEB);
    c[ImGuiCol_TextSelectedBg] = rgb(0x1F6FEB, 0.25f);
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    ase::viewer::Fonts fonts;
#ifdef _WIN32
    if (std::filesystem::exists("C:/Windows/Fonts/segoeui.ttf")) fonts.regular = io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeui.ttf", 17.0f);
    if (std::filesystem::exists("C:/Windows/Fonts/seguisb.ttf")) fonts.semibold = io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/seguisb.ttf", 17.0f);
#endif
    if (!fonts.semibold) fonts.semibold = fonts.regular;
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init(nullptr);

    {
        // The model pack is baked next to the executable by the build.
        const auto pack = std::filesystem::absolute(argv[0]).parent_path() / "models.bin";
        std::unique_ptr<ase::viewer::Viewer> viewer;
        std::unique_ptr<ase::viewer::GenesisViewer> lab_viewer;
        if (lab) {
            if (step) lab->step(step);
            lab_viewer = std::make_unique<ase::viewer::GenesisViewer>(std::move(lab), fonts, ase::viewer::GenesisViewer::dark_from_prefs());
            lab_viewer->open({open.select, open.tab, open.view, speed});
        } else {
            if (step) l.host->step(step);
            viewer = std::make_unique<ase::viewer::Viewer>(std::move(l.host), std::move(l.notice), fonts, pack);
            viewer->open(open);
        }
        while (!glfwWindowShouldClose(window)) {
            glfwPollEvents();
            if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) != 0) {
                ImGui_ImplGlfw_Sleep(10);
                continue;
            }
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            if (lab_viewer) lab_viewer->draw();
            else viewer->draw();
            ImGui::Render();
            int w = 0, h = 0;
            glfwGetFramebufferSize(window, &w, &h);
            glViewport(0, 0, w, h);
            glClearColor(0.894f, 0.918f, 0.902f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            glfwSwapBuffers(window);
        }
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
