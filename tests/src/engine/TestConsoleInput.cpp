/*
* Copyright (c) 2026, NVIDIA CORPORATION. All rights reserved.
*
* Permission is hereby granted, free of charge, to any person obtaining a
* copy of this software and associated documentation files (the "Software"),
* to deal in the Software without restriction, including without limitation
* the rights to use, copy, modify, merge, publish, distribute, sublicense,
* and/or sell copies of the Software, and to permit persons to whom the
* Software is furnished to do so, subject to the following conditions:
*
* The above copyright notice and this permission notice shall be included in
* all copies or substantial portions of the Software.
*
* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/

#include <donut/app/ConsoleInputModel.h>
#include <donut/app/Camera.h>
#include <donut/app/imgui_console.h>
#include <donut/app/imgui_renderer.h>
#include <donut/core/log.h>
#include <donut/engine/ConsoleManager.h>
#include <donut/tests/utils.h>
#include <imgui_internal.h>
#include <atomic>
#include <cmath>
#include <thread>
#include <cstring>
#include <cstdio>
#include <utility>

using namespace donut::app;
using namespace donut::engine::console;

static void TestCompletionAndNavigation()
{
    auto interpreter = std::make_shared<Interpreter>();
    ConsoleVariable first("keyboardTestAlpha", "1", ConsoleVariableFlags::Integer, "First description\nSecond line");
    ConsoleVariable second("keyboardTestBeta", "false", ConsoleVariableFlags::Boolean, "  ");
    ConsoleInputModel input(interpreter);
    input.SetInput("keyboardTest", 12);
    input.HandleKey(ConsoleInputKey::CompleteForward);
    CHECK(input.HasSuggestions());
    CHECK(input.GetSelectedCandidate() == -1);
    CHECK(input.GetCompletion().candidates.size() == 2);
    CHECK(input.GetCompletion().candidates.front().description == first.GetDescription());
    CHECK(input.GetCompletion().candidates.back().description == "No description available.");
    input.HandleKey(ConsoleInputKey::Previous);
    CHECK(input.GetSelectedCandidate() == 1);
    CHECK(input.GetInput() == "keyboardTest");
    input.HandleKey(ConsoleInputKey::Next);
    CHECK(input.GetSelectedCandidate() == 0);
    input.HandleKey(ConsoleInputKey::CompleteBackward);
    CHECK(input.GetInput() == "keyboardTestBeta");
    CHECK(input.HandleKey(ConsoleInputKey::Accept) == ConsoleInputAction::None);
    CHECK(!input.HasSuggestions());
    CHECK(input.TakeSubmission().empty());
    CHECK(input.HandleKey(ConsoleInputKey::Accept) == ConsoleInputAction::Submit);
    CHECK(input.TakeSubmission() == "keyboardTestBeta");

    input.SetInput("keyboardTest", 12);
    input.HandleKey(ConsoleInputKey::CompleteForward);
    input.HandleKey(ConsoleInputKey::CompleteForward);
    CHECK(input.GetInput() == "keyboardTestAlpha");
    CHECK(input.HandleKey(ConsoleInputKey::Cancel) == ConsoleInputAction::None);
    CHECK(input.GetInput() == "keyboardTest");
    CHECK(input.GetCursorPosition() == 12);
    CHECK(input.HandleKey(ConsoleInputKey::Cancel) == ConsoleInputAction::Close);

    input.HandleKey(ConsoleInputKey::CompleteForward);
    CHECK(input.GetSelectedCandidate() == -1);
    CHECK(input.HandleKey(ConsoleInputKey::Accept) == ConsoleInputAction::Submit);
    CHECK(input.TakeSubmission() == "keyboardTest");

    input.SetInput("set keyboardTestAl 42", 18);
    input.HandleKey(ConsoleInputKey::CompleteForward);
    CHECK(input.GetInput() == "set keyboardTestAlpha 42");
    CHECK(input.GetCursorPosition() == 21);
    input.SetInput("noSuchKeyboardVariable", 22);
    input.HandleKey(ConsoleInputKey::CompleteForward);
    CHECK(!input.HasSuggestions());
    CHECK(input.GetInput() == "noSuchKeyboardVariable");

    input.SetInput("", 0);
    input.HandleKey(ConsoleInputKey::CompleteForward);
    CHECK(input.HasSuggestions());
    CHECK(input.GetSelectedCandidate() == -1);
    input.HandleKey(ConsoleInputKey::CompleteBackward);
    CHECK(input.GetSelectedCandidate() == int(input.GetCompletion().candidates.size()) - 1);
}

static void TestCaseInsensitiveCommonPrefix()
{
    ConsoleVariable first("caseKeyboardSharedAlpha", "1", ConsoleVariableFlags::Integer, "Alpha description");
    ConsoleVariable second("CaseKeyboardSharedBeta", "2", ConsoleVariableFlags::Integer, "Beta description");
    ConsoleInputModel input(std::make_shared<Interpreter>());
    const std::string draft = "cAsEkEy";
    input.SetInput(draft, draft.size());
    input.HandleKey(ConsoleInputKey::CompleteForward);
    CHECK(input.HasSuggestions() && input.GetCompletion().candidates.size() == 2);
    CHECK(input.GetSelectedCandidate() == -1);
    CHECK(input.GetInput() == "CaseKeyboardShared");
    CHECK(input.TakeSubmission().empty());
    input.HandleKey(ConsoleInputKey::Cancel);
    CHECK(input.GetInput() == draft && input.GetCursorPosition() == draft.size());

    const std::string fullPrefix = "cAsEkEyBoArDsHaReD";
    input.SetInput(fullPrefix, fullPrefix.size());
    input.HandleKey(ConsoleInputKey::CompleteForward);
    CHECK(input.GetInput() == fullPrefix);
    input.HandleKey(ConsoleInputKey::CompleteForward);
    CHECK(input.GetInput() == second.GetName());
    CHECK(input.GetCompletion().candidates.front().description == second.GetDescription());
    CHECK(input.HandleKey(ConsoleInputKey::Accept) == ConsoleInputAction::None);
    CHECK(input.TakeSubmission().empty());
    CHECK(input.HandleKey(ConsoleInputKey::Accept) == ConsoleInputAction::Submit);
    CHECK(input.TakeSubmission() == second.GetName());

    const std::string middle = "set CASEKEYBOARDSHAREDAWrong 4";
    input.SetInput(middle, std::string("set CASEKEYBOARDSHAREDA").size());
    input.HandleKey(ConsoleInputKey::CompleteForward);
    CHECK(!input.HasSuggestions());
    CHECK(input.GetInput() == "set caseKeyboardSharedAlpha 4");

    ConsoleVariable lowerSpelling("caseKeyboardTwin", "1", ConsoleVariableFlags::Integer);
    ConsoleVariable upperSpelling("CaseKeyboardTwin", "2", ConsoleVariableFlags::Integer);
    const std::string twinDraft = "CASEKEYBOARDTWIN";
    input.SetInput(twinDraft, twinDraft.size());
    input.HandleKey(ConsoleInputKey::CompleteForward);
    CHECK(input.GetCompletion().candidates.size() == 2 && input.GetInput() == twinDraft);
    input.HandleKey(ConsoleInputKey::CompleteForward);
    CHECK(input.GetInput() == upperSpelling.GetName());
    input.HandleKey(ConsoleInputKey::CompleteForward);
    CHECK(input.GetInput() == lowerSpelling.GetName());

    ScopedCommandRegistration command("caseKeyboardSuggestions", "Complete quoted arguments.",
        [](const auto&)
    {
        return Command::Result{ true, {} };
    },
        [](std::string_view, size_t)
    {
        return std::vector<std::string>{ "Shared PathAlpha", "sHARED pATHBeta" };
    });
    const std::string quoted = "caseKeyboardSuggestions \"sHa";
    input.SetInput(quoted, quoted.size());
    input.HandleKey(ConsoleInputKey::CompleteForward);
    CHECK(input.GetInput() == "caseKeyboardSuggestions \"Shared Path\"");
    input.HandleKey(ConsoleInputKey::CompleteForward);
    CHECK(input.GetInput() == "caseKeyboardSuggestions \"Shared PathAlpha\"");
    input.HandleKey(ConsoleInputKey::Cancel);
    CHECK(input.GetInput() == quoted);
}

static void TestHistoryAndScrollIsolation()
{
    ConsoleInputModel input(std::make_shared<Interpreter>());
    input.HandleKey(ConsoleInputKey::Previous);
    CHECK(input.GetInput().empty());
    input.SetInput("echo first", 10);
    CHECK(input.HandleKey(ConsoleInputKey::Accept) == ConsoleInputAction::Submit);
    input.TakeSubmission();
    input.SetInput("unfinished draft", 6);
    input.HandleKey(ConsoleInputKey::Previous);
    CHECK(input.GetInput() == "echo first");
    input.HandleKey(ConsoleInputKey::Previous);
    CHECK(input.GetInput() == "echo first");
    input.HandleKey(ConsoleInputKey::ScrollBeginning);
    CHECK(input.TakeScrollAction() == ConsoleScrollAction::Beginning);
    CHECK(input.GetInput() == "echo first");
    input.HandleKey(ConsoleInputKey::Next);
    CHECK(input.GetInput() == "unfinished draft");
    CHECK(input.GetCursorPosition() == 6);
    input.SetInput("", 0);
    input.HandleKey(ConsoleInputKey::CompleteForward);
    input.HandleKey(ConsoleInputKey::Next);
    const int selected = input.GetSelectedCandidate();
    for (const auto key : { ConsoleInputKey::ScrollPageBackward, ConsoleInputKey::ScrollPageForward,
        ConsoleInputKey::ScrollBeginning, ConsoleInputKey::ScrollEnd })
    {
        input.HandleKey(key);
        CHECK(input.GetSelectedCandidate() == selected);
        CHECK(input.GetInput().empty());
    }
    input.ClearHistory();
    input.EndCompletion();
    input.HandleKey(ConsoleInputKey::Previous);
    CHECK(input.GetInput().empty());
}

static void TestMetadataAndRemoval()
{
    ConsoleInputModel input(std::make_shared<Interpreter>());
    ConsoleVariable first("keyboardMetadataOne", "a", ConsoleVariableFlags::String, "Original");
    auto second = std::make_unique<ConsoleVariable>("keyboardMetadataTwo", "b", ConsoleVariableFlags::String, "Second");
    input.SetInput("keyboardMetadata", 16);
    input.HandleKey(ConsoleInputKey::CompleteForward);
    first.SetDescription("Changed\nMultiline description");
    input.RefreshCompletion();
    CHECK(input.GetCompletion().candidates.front().description == first.GetDescription());
    input.HandleKey(ConsoleInputKey::Previous);
    CHECK(input.GetSelectedCandidate() == 1);
    second.reset();
    input.RefreshCompletion();
    CHECK(input.GetCompletion().candidates.size() == 1);
    CHECK(input.GetSelectedCandidate() == -1);
    CHECK(input.GetInput() == "keyboardMetadata");
    input.SetInput(input.GetInput(), 3);
    CHECK(!input.HasSuggestions());
}

static void TestCameraCancellation()
{
    FirstPersonCamera camera;
    camera.KeyboardUpdate(GLFW_KEY_W, 0, GLFW_PRESS, 0);
    camera.AnimateSmooth(0.1f);
    camera.CancelInput();
    const auto position = camera.GetPosition();
    const auto direction = camera.GetDir();
    camera.MouseButtonUpdate(GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
    camera.MousePosUpdate(4000, 3000);
    camera.AnimateSmooth(0.1f);
    CHECK(donut::math::all(camera.GetPosition() == position));
    CHECK(donut::math::all(camera.GetDir() == direction));
}

class HeadlessDeviceManager final : public DeviceManager
{
public:
    bool EnumerateAdapters(std::vector<donut::app::AdapterInfo>&) override
    {
        return false;
    }
    bool CreateInstanceInternal() override
    {
        return false;
    }
    bool CreateDevice() override
    {
        return false;
    }
    bool CreateSwapChain() override
    {
        return false;
    }
    void DestroyDeviceAndSwapChain() override
    {
    }
    void ResizeSwapChain() override
    {
    }
    bool BeginFrame() override
    {
        return false;
    }
    bool Present() override
    {
        return false;
    }
    nvrhi::IDevice* GetDevice() const override
    {
        return nullptr;
    }
    const char* GetRendererString() const override
    {
        return "Headless console test";
    }
    nvrhi::GraphicsAPI GetGraphicsAPI() const override
    {
        return nvrhi::GraphicsAPI::D3D12;
    }
    nvrhi::ITexture* GetCurrentBackBuffer() override
    {
        return nullptr;
    }
    nvrhi::ITexture* GetBackBuffer(uint32_t) override
    {
        return nullptr;
    }
    uint32_t GetCurrentBackBufferIndex() override
    {
        return 0;
    }
    uint32_t GetBackBufferCount() override
    {
        return 0;
    }
};

class HeadlessRenderer final : public ImGui_Renderer
{
public:
    explicit HeadlessRenderer(DeviceManager* manager) : ImGui_Renderer(manager)
    {
    }
    std::array<char, 128> applicationInput{};
    bool applicationFocusPending = false;
    void BeginForTest()
    {
        BeginInputFrame();
    }
    void BuildForTest()
    {
        BuildUserInterface();
    }
    void buildUI() override
    {
        ImGui::SetNextWindowPos(ImVec2(20.0f, 20.0f));
        ImGui::SetNextWindowSize(ImVec2(300.0f, 200.0f));
        ImGui::Begin("Application panel");
        ImGui::TextUnformatted("The console must stay above this panel.");
        if (applicationFocusPending)
        {
            ImGui::SetKeyboardFocusHere();
            applicationFocusPending = false;
        }
        ImGui::InputText("Application input", applicationInput.data(), applicationInput.size());
        ImGui::End();
    }
};

class DisplayFixture
{
public:
    HeadlessDeviceManager deviceManager;
    HeadlessRenderer renderer{ &deviceManager };
    std::shared_ptr<ImGui_Console> console;

    DisplayFixture(bool overlayEnabled = true, bool initiallyOpen = true,
        int toggleKey = GLFW_KEY_GRAVE_ACCENT)
    {
        auto& inputOutput = ImGui::GetIO();
        inputOutput.IniFilename = nullptr;
        inputOutput.DisplaySize = ImVec2(900.0f, 720.0f);
        inputOutput.DeltaTime = 1.0f / 60.0f;
        inputOutput.Fonts->AddFontDefault();
        inputOutput.Fonts->Build();
        ImGui_Console::Options options;
        options.capture_log = false;
        options.overlayEnabled = overlayEnabled;
        options.toggleKey = toggleKey;
        options.queuedExecution = true;
        options.show_info = true;
        console = std::make_shared<ImGui_Console>(std::make_shared<Interpreter>(), options);
        renderer.AttachConsole(console);
        deviceManager.AddRenderPassToBack(&renderer);
        if (initiallyOpen && !console->IsOpen())
        {
            CHECK(renderer.KeyboardUpdate(toggleKey, 0, GLFW_PRESS, 0));
        }
        Frames(16);
    }

    ~DisplayFixture()
    {
        renderer.DetachConsole();
        deviceManager.RemoveRenderPass(&renderer);
        ConsoleManager::Get().ClearQueuedCommands();
    }

    void Frame()
    {
        renderer.Animate(1.0f / 60.0f);
        renderer.BeginForTest();
        renderer.BuildForTest();
        ImGui::Render();
    }
    void Frames(int count = 4)
    {
        for (int index = 0; index < count; ++index)
        {
            Frame();
        }
    }
    std::string CaptureRenderedText()
    {
        renderer.Animate(1.0f / 60.0f);
        renderer.BeginForTest();
        ImGui::LogToBuffer();
        renderer.BuildForTest();
        const std::string text(GImGui->LogBuffer.begin(), GImGui->LogBuffer.end());
        ImGui::LogFinish();
        ImGui::Render();
        return text;
    }
    void Type(const char* text)
    {
        for (const char* character = text; *character; ++character)
        {
            CHECK(renderer.KeyboardCharInput(static_cast<unsigned char>(*character), 0));
        }
    }
    void Key(int key, int modifiers = 0)
    {
        CHECK(renderer.KeyboardUpdate(key, 0, GLFW_PRESS, modifiers));
        CHECK(renderer.KeyboardUpdate(key, 0, GLFW_RELEASE, modifiers));
    }
    void FocusConsole()
    {
        auto* window = ImGui::FindWindowByName("Console");
        CHECK(window != nullptr);
        ImGui::FocusWindow(window);
        ImGui::ActivateItemByID(window->GetID("##ConsoleInput"));
        GImGui->NavNextActivateFlags = ImGuiActivateFlags_PreferInput;
        Frames();
    }
    std::string Input() const
    {
        return std::string(GImGui->InputTextState.TextA.Data, size_t(GImGui->InputTextState.TextLen));
    }
    ImGuiWindow* Window(const char* fragment)
    {
        for (auto* window : GImGui->Windows)
        {
            if (std::strstr(window->Name, fragment))
            {
                return window;
            }
        }
        throw std::runtime_error(std::string("Missing ImGui window: ") + fragment);
    }
};

static void TestAttachedDisplayCommandCompletion()
{
    DisplayFixture display;
    auto& manager = ConsoleManager::Get();
    const auto* command = manager.FindCommand("listConsoleCommands");
    CHECK(command != nullptr);
    const std::string prefix = "LiStCoNsOlE";
    display.Type(prefix.c_str());
    display.Frames();
    display.Key(GLFW_KEY_TAB);
    display.Frames();
    CHECK(display.Input() == prefix);
    const std::string suggestions = display.CaptureRenderedText();
    CHECK(suggestions.find("listConsoleCommands") != std::string::npos);
    CHECK(suggestions.find("listConsoleVariables") != std::string::npos);
    CHECK(suggestions.find(command->GetDescription()) != std::string::npos);
    CHECK(manager.GetQueuedCommandCount() == 0);

    display.Key(GLFW_KEY_DOWN);
    display.Frames();
    CHECK(display.Input() == prefix);
    CHECK(display.CaptureRenderedText().find(command->GetDescription()) != std::string::npos);
    display.Key(GLFW_KEY_ENTER);
    display.Frames();
    CHECK(display.Input() == command->GetName());
    CHECK(manager.GetQueuedCommandCount() == 0);

    display.Key(GLFW_KEY_ENTER);
    display.Frames();
    CHECK(manager.GetQueuedCommandCount() == 1);
    CHECK(display.Input().empty());
    const auto results = manager.ProcessQueuedCommands();
    CHECK(results.size() == 1 && results.front().status);
    CHECK(results.front().output.find(command->GetName() + " - " + command->GetDescription()) != std::string::npos);
}

static void TestAttachedDisplaySubmissionAndOrdering()
{
    DisplayFixture display;
    CHECK(display.console->IsOpen());
    display.Type("echo keyboardOnly");
    display.Frames();
    CHECK(ConsoleManager::Get().GetQueuedCommandCount() == 0);
    CHECK(display.Input() == "echo keyboardOnly");
    display.Key(GLFW_KEY_ENTER);
    display.Type("x");
    display.Frames(8);
    auto results = ConsoleManager::Get().ProcessQueuedCommands();
    CHECK(results.size() == 1);
    CHECK(results.front().status);
    CHECK(results.front().output.find("keyboardOnly") != std::string::npos);
    CHECK(results.front().output.find("keyboardOnlyx") == std::string::npos);
    CHECK(display.Input() == "x");
    display.Key(GLFW_KEY_BACKSPACE);
    display.Frames();
    CHECK(display.Input().empty());

    CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_GRAVE_ACCENT, 0, GLFW_REPEAT, GLFW_MOD_SHIFT));
    CHECK(display.renderer.KeyboardCharInput('~', GLFW_MOD_SHIFT));
    CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_GRAVE_ACCENT, 0, GLFW_REPEAT, 0));
    CHECK(display.renderer.KeyboardCharInput('`', 0));
    display.Frames();
    CHECK(display.Input().empty());
    CHECK(display.console->IsOpen());

    ConsoleVariable first("displayCompletionAlpha", "1", ConsoleVariableFlags::Integer, "Alpha description");
    ConsoleVariable second("displayCompletionBeta", "2", ConsoleVariableFlags::Integer, "Beta description");
    display.Type("displayCompletion");
    display.Frames();
    display.Key(GLFW_KEY_TAB);
    display.Key(GLFW_KEY_DOWN);
    display.Frames(6);
    display.Key(GLFW_KEY_ENTER);
    display.Frames();
    CHECK(display.Input() == "displayCompletionAlpha");
    CHECK(ConsoleManager::Get().GetQueuedCommandCount() == 0);
    display.Key(GLFW_KEY_ENTER);
    display.Frames();
    CHECK(ConsoleManager::Get().ProcessQueuedCommands().size() == 1);

    display.Type("displayCompletion");
    display.Frames();
    display.Key(GLFW_KEY_TAB);
    display.Type("Z");
    display.Frames(8);
    CHECK(display.Input() == "displayCompletionZ");
    display.Key(GLFW_KEY_BACKSPACE);
    display.Frames();
    display.Key(GLFW_KEY_TAB);
    display.Key(GLFW_KEY_TAB);
    display.Frames(8);
    CHECK(display.Input() == "displayCompletionAlpha");
    display.Key(GLFW_KEY_ESCAPE);
    display.Frames();
    CHECK(display.Input() == "displayCompletion");
    CHECK(display.console->IsOpen());
    display.Key(GLFW_KEY_ESCAPE);
    display.Frames(20);
    CHECK(!display.console->IsCapturingInput());
}

static void TestToggleUnicodeSuppression()
{
    DisplayFixture display(true, false);
    CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_GRAVE_ACCENT, 0, GLFW_PRESS, 0));
    CHECK(display.renderer.KeyboardCharInput(U'\u00B2', 0));
    CHECK(display.renderer.KeyboardCharInput(U'\u0301', 0));
    display.Frames();
    CHECK(display.console->IsOpen());
    CHECK(display.Input().empty());

    CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_GRAVE_ACCENT, 0, GLFW_REPEAT, GLFW_MOD_SHIFT));
    CHECK(display.renderer.KeyboardCharInput(U'\u00B2', GLFW_MOD_SHIFT));
    CHECK(display.renderer.KeyboardCharInput(U'\u0301', GLFW_MOD_SHIFT));
    display.Frames();
    CHECK(display.console->IsOpen());
    CHECK(display.Input().empty());

    CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_GRAVE_ACCENT, 0, GLFW_REPEAT, 0));
    CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_GRAVE_ACCENT, 0, GLFW_RELEASE, 0));
    CHECK(display.renderer.KeyboardCharInput('`', 0));
    display.Frames();
    CHECK(display.Input() == "`");
}

static void TestToggleSuppressionBoundaries()
{
    {
        DisplayFixture display;
        CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_GRAVE_ACCENT, 0, GLFW_REPEAT, 0));
        CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_APOSTROPHE, 0, GLFW_PRESS, 0));
        CHECK(display.renderer.KeyboardCharInput('`', 0));
        CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_APOSTROPHE, 0, GLFW_RELEASE, 0));
        display.Frames();
        CHECK(display.Input() == "`");
    }
    {
        DisplayFixture display;
        CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_GRAVE_ACCENT, 0, GLFW_REPEAT, 0));
        display.Frames();
        CHECK(display.renderer.KeyboardCharInput('~', 0));
        display.Frames();
        CHECK(display.Input() == "~");
    }
    {
        DisplayFixture display;
        CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_GRAVE_ACCENT, 0, GLFW_REPEAT, 0));
        display.deviceManager.WindowFocusCallback(0);
        display.deviceManager.WindowFocusCallback(1);
        CHECK(display.renderer.KeyboardCharInput('`', 0));
        display.Frames();
        CHECK(display.Input() == "`");
    }
    {
        DisplayFixture display;
        CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_GRAVE_ACCENT, 0, GLFW_REPEAT, 0));
        display.renderer.DetachConsole();
        CHECK(!display.console->KeyboardCharInput('`'));
        display.renderer.AttachConsole(display.console);
        display.console->Open();
        display.Frames();
        CHECK(display.renderer.KeyboardCharInput(U'\u00B2', 0));
        display.Frames();
        CHECK(display.Input() == "\xC2\xB2");
    }
}

static void TestCustomToggleTextSuppression()
{
    {
        DisplayFixture display(true, false, GLFW_KEY_F1);
        CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_F1, 0, GLFW_PRESS, 0));
        CHECK(display.renderer.KeyboardCharInput('`', 0));
        CHECK(display.renderer.KeyboardCharInput(U'\u00B2', 0));
        display.Frames();
        CHECK(display.console->IsOpen());
        CHECK(display.Input() == "`\xC2\xB2");
    }
    {
        DisplayFixture display(true, false, GLFW_KEY_APOSTROPHE);
        CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_APOSTROPHE, 0, GLFW_PRESS, 0));
        CHECK(display.renderer.KeyboardCharInput(U'\u00E4', 0));
        display.Frames();
        CHECK(display.console->IsOpen());
        CHECK(display.Input().empty());
    }
}

static void TestActualOutputScrollingAndOverlayOrder()
{
    DisplayFixture display;
    for (int index = 0; index < 120; ++index)
    {
        display.console->Print("Scrollback line %d", index);
    }
    display.Frames();
    auto* output = display.Window("/Output_");
    CHECK(output->ScrollMax.y > 0.0f);
    CHECK(std::abs(output->Scroll.y - output->ScrollMax.y) < 1.0f);
    display.console->Print("New tail line");
    display.Frames();
    CHECK(std::abs(output->Scroll.y - output->ScrollMax.y) < 1.0f);
    display.Type("draft text");
    display.Frames();
    display.Key(GLFW_KEY_PAGE_UP);
    display.Frames();
    CHECK(output->Scroll.y < output->ScrollMax.y - 10.0f);
    const float olderPosition = output->Scroll.y;
    display.console->Print("Another tail line");
    display.Frames();
    CHECK(std::abs(output->Scroll.y - olderPosition) < 1.0f);
    CHECK(display.Input() == "draft text");
    display.Key(GLFW_KEY_HOME, GLFW_MOD_CONTROL);
    display.Frames();
    CHECK(output->Scroll.y < 1.0f);
    display.Key(GLFW_KEY_END, GLFW_MOD_CONTROL);
    display.Frames();
    CHECK(std::abs(output->Scroll.y - output->ScrollMax.y) < 1.0f);
    CHECK(display.Input() == "draft text");
    ImGui::FocusWindow(display.Window("Application panel"));
    display.Frames();
    CHECK(display.Window("Console")->BeginOrderWithinContext > display.Window("Application panel")->BeginOrderWithinContext);
    int consoleOrder = -1;
    int applicationOrder = -1;
    for (int index = 0; index < GImGui->Windows.Size; ++index)
    {
        if (GImGui->Windows[index] == ImGui::FindWindowByName("Console"))
        {
            consoleOrder = index;
        }
        if (GImGui->Windows[index] == ImGui::FindWindowByName("Application panel"))
        {
            applicationOrder = index;
        }
    }
    CHECK(consoleOrder > applicationOrder);
}

static void TestCompactCompletionGeometry()
{
    std::string description = "Movement speed in scene units per second.\n";
    for (int index = 0; index < 30; ++index)
    {
        description += "Full description line " + std::to_string(index) + ".\n";
    }
    ConsoleVariable first("compactDisplayAlpha", "1", ConsoleVariableFlags::Integer, description.c_str());
    ConsoleVariable second("compactDisplayBeta", "2", ConsoleVariableFlags::Integer, "Second description");
    DisplayFixture display;
    ImGui::GetIO().DisplaySize = ImVec2(720.0f, 560.0f);
    ImGui::GetIO().FontGlobalScale = 1.5f;
    display.Type("compactDisplay");
    display.Frames();
    display.Key(GLFW_KEY_TAB);
    display.Frames();
    display.Key(GLFW_KEY_DOWN);
    display.Frames();
    auto* details = display.Window("/CompletionDescription_");
    auto* candidates = display.Window("/CompletionCandidates_");
    auto* output = display.Window("/Output_");
    auto* consoleWindow = ImGui::FindWindowByName("Console");
    const float textHeight = ImGui::GetTextLineHeight();
    CHECK(details->InnerRect.GetHeight() >= textHeight * 2.0f);
    CHECK(candidates->InnerRect.GetHeight() >= textHeight * 2.0f + ImGui::GetStyle().ItemSpacing.y);
    CHECK(output->InnerRect.GetHeight() >= textHeight);
    CHECK(consoleWindow->ScrollMax.y < 1.0f);
    CHECK(details->InnerRect.Max.y + ImGui::GetFrameHeight() <= consoleWindow->InnerRect.Max.y);
    const std::string originalInput = display.Input();
    for (int index = 0; index < 50; ++index)
    {
        display.Key(GLFW_KEY_DOWN, GLFW_MOD_CONTROL);
        display.Frames();
    }
    CHECK(std::abs(details->Scroll.y - details->ScrollMax.y) < 1.0f);
    CHECK(display.Input() == originalInput);
    CHECK(ConsoleManager::Get().GetQueuedCommandCount() == 0);
}

static void TestScrollbarDragPreservesReaderPosition()
{
    DisplayFixture display;
    auto& inputOutput = ImGui::GetIO();
    inputOutput.ConfigScrollbarScrollByPage = false;
    for (int index = 0; index < 200; ++index)
    {
        display.console->Print("Mouse scrollback line %d", index);
    }
    display.Frames();
    auto* output = display.Window("/Output_");
    CHECK(output->ScrollbarY);
    const ImRect scrollbar = ImGui::GetWindowScrollbarRect(output, ImGuiAxis_Y);
    const float scrollbarCenter = (scrollbar.Min.x + scrollbar.Max.x) * 0.5f;
    inputOutput.AddMousePosEvent(scrollbarCenter, scrollbar.Max.y - 8.0f);
    display.Frame();
    inputOutput.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    display.Frame();
    inputOutput.AddMousePosEvent(scrollbarCenter, (scrollbar.Min.y + scrollbar.Max.y) * 0.5f);
    display.Frame();
    CHECK(GImGui->ActiveId == ImGui::GetWindowScrollbarID(output, ImGuiAxis_Y));
    display.Type("draft retained during drag");
    inputOutput.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    display.Frames(8);
    CHECK(display.Input() == "draft retained during drag");
    const float olderPosition = output->Scroll.y;
    CHECK(olderPosition < output->ScrollMax.y - 10.0f);
    display.console->Print("New output while reading older text");
    display.Frames();
    CHECK(std::abs(output->Scroll.y - olderPosition) < 1.0f);

    inputOutput.AddMousePosEvent(scrollbarCenter, (scrollbar.Min.y + scrollbar.Max.y) * 0.5f);
    display.Frame();
    inputOutput.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    display.Frame();
    inputOutput.AddMousePosEvent(scrollbarCenter, scrollbar.Max.y + 10.0f);
    display.Frame();
    inputOutput.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    display.Frames();
    CHECK(std::abs(output->Scroll.y - output->ScrollMax.y) < 1.0f);
    display.console->Print("Tail following resumes after dragging to bottom");
    display.Frames();
    CHECK(std::abs(output->Scroll.y - output->ScrollMax.y) < 1.0f);
}

static void TestLongCompletionDescriptionGeometry()
{
    std::string description;
    for (int index = 0; index < 40; ++index)
    {
        description += "Description paragraph " + std::to_string(index) + ": readable with keyboard scrolling in a narrow console.\n";
    }
    ConsoleVariable first("displayDescriptionAlpha", "1", ConsoleVariableFlags::Integer, description.c_str());
    ConsoleVariable second("displayDescriptionBeta", "2", ConsoleVariableFlags::Integer, "Second description");
    DisplayFixture display;
    ImGui::GetIO().DisplaySize.x = 540.0f;
    display.Type("displayDescription");
    display.Frames();
    display.Key(GLFW_KEY_TAB);
    display.Frames();
    display.Key(GLFW_KEY_DOWN);
    display.Frames();
    auto* details = display.Window("/CompletionDescription_");
    auto* candidates = display.Window("/CompletionCandidates_");
    CHECK(details->ScrollMax.y > details->InnerRect.GetHeight());
    CHECK(details->Scroll.y < 1.0f);
    CHECK(details->InnerRect.GetHeight() > ImGui::GetTextLineHeight());
    CHECK(candidates->InnerRect.Max.y < details->InnerRect.Min.y);
    const std::string originalInput = display.Input();
    for (int index = 0; index < 80; ++index)
    {
        display.Key(GLFW_KEY_DOWN, GLFW_MOD_CONTROL);
        display.Frames();
    }
    CHECK(std::abs(details->Scroll.y - details->ScrollMax.y) < 1.0f);
    CHECK(display.Input() == originalInput);
    CHECK(candidates->Scroll.y < 1.0f);
    for (int index = 0; index < 80; ++index)
    {
        display.Key(GLFW_KEY_UP, GLFW_MOD_CONTROL);
        display.Frames();
    }
    CHECK(details->Scroll.y < 1.0f);
    CHECK(display.Input() == originalInput);
}

static void TestCaptureTransferAndModifierCancellation()
{
    {
        DisplayFixture display(true, false);
        display.renderer.applicationFocusPending = true;
        display.Frames();
        display.Type("existing application text");
        display.Frames();
        CHECK(std::string(display.renderer.applicationInput.data()) == "existing application text");
        CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_GRAVE_ACCENT, 0, GLFW_PRESS, 0));
        CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_E, 0, GLFW_PRESS, 0));
        display.Type("echo new console text");
        CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_E, 0, GLFW_RELEASE, 0));
        display.Frames(8);
        CHECK(std::string(display.renderer.applicationInput.data()) == "existing application text");
        CHECK(display.Input() == "echo new console text");
        CHECK(ConsoleManager::Get().GetQueuedCommandCount() == 0);
        display.renderer.applicationFocusPending = true;
        display.Frames();
        display.Type(" additional");
        display.Frames();
        CHECK(std::string(display.renderer.applicationInput.data()) == "existing application text");
        CHECK(display.Input() == "echo new console text additional");
    }
    ConsoleVariable first("focusTestAlpha", "1", ConsoleVariableFlags::Integer, "Alpha");
    ConsoleVariable second("focusTestBeta", "2", ConsoleVariableFlags::Integer, "Beta");
    for (const int modifier : { GLFW_MOD_CONTROL, GLFW_MOD_SHIFT })
    {
        DisplayFixture display;
        display.Type("focusTest");
        display.Frames();
        display.Key(GLFW_KEY_TAB);
        display.Frames();
        display.renderer.KeyboardUpdate(modifier == GLFW_MOD_CONTROL ? GLFW_KEY_LEFT_CONTROL : GLFW_KEY_LEFT_SHIFT,
            0, GLFW_PRESS, modifier);
        display.Frames();
        display.deviceManager.WindowFocusCallback(0);
        // The operating system may omit key-up events while another application has focus.
        display.deviceManager.WindowFocusCallback(1);
        display.Frames();
        if (modifier == GLFW_MOD_CONTROL)
        {
            display.Key(GLFW_KEY_DOWN);
            display.Frames();
            display.Key(GLFW_KEY_ENTER);
        }
        else
        {
            display.Key(GLFW_KEY_TAB);
        }
        display.Frames();
        CHECK(display.Input() == "focusTestAlpha");
        CHECK(ConsoleManager::Get().GetQueuedCommandCount() == 0);
    }
}

static void TestRolloverOrderingAndFloatingOwnership()
{
    ConsoleVariable first("rolloverTestAlpha", "1", ConsoleVariableFlags::Integer, "Alpha");
    ConsoleVariable second("rolloverTestBeta", "2", ConsoleVariableFlags::Integer, "Beta");
    {
        DisplayFixture display;
        display.Type("rolloverTest");
        display.Frames();
        display.Key(GLFW_KEY_TAB);
        display.Frames();
        CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_TAB, 0, GLFW_PRESS, 0));
        CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_LEFT, 0, GLFW_PRESS, 0));
        CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_TAB, 0, GLFW_RELEASE, 0));
        CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_LEFT, 0, GLFW_RELEASE, 0));
        display.Frames(8);
        CHECK(display.Input() == "rolloverTestAlpha");
        CHECK(GImGui->InputTextState.GetCursorPos() == int(display.Input().size()) - 1);
        display.Key(GLFW_KEY_ESCAPE);
        display.Frames(20);
        CHECK(!display.console->IsOpen());
        CHECK(ConsoleManager::Get().GetQueuedCommandCount() == 0);
    }
    {
        DisplayFixture display(false, false);
        display.FocusConsole();
        display.Type("echo saved");
        display.Frames();
        CHECK(display.Input() == "echo saved");
        display.renderer.applicationFocusPending = true;
        display.Frames();
        display.Type("other field");
        display.Frames();
        display.Key(GLFW_KEY_ENTER);
        display.Frames();
        display.FocusConsole();
        CHECK(ConsoleManager::Get().GetQueuedCommandCount() == 0);
        CHECK(display.Input() == "echo saved");
    }
}

static void TestAttachedFloatingVisibility()
{
    DisplayFixture display(false, false);
    display.console->Print("floating-visibility-marker");
    CHECK(display.console->IsOpen());
    CHECK(!display.console->IsCapturingInput());
    CHECK(display.CaptureRenderedText().find("floating-visibility-marker") != std::string::npos);
    auto* window = display.Window("Console");
    CHECK(window->HasCloseButton);

    display.console->Close();
    CHECK(!display.console->IsOpen());
    CHECK(!display.console->IsCapturingInput());
    CHECK(display.CaptureRenderedText().find("floating-visibility-marker") == std::string::npos);
    CHECK(!window->Active);
    display.renderer.DetachConsole();
    display.renderer.AttachConsole(display.console);
    CHECK(!display.console->IsOpen());
    CHECK(display.CaptureRenderedText().find("floating-visibility-marker") == std::string::npos);

    display.Key(GLFW_KEY_GRAVE_ACCENT);
    display.Frames();
    CHECK(display.console->IsOpen());
    CHECK(display.CaptureRenderedText().find("floating-visibility-marker") != std::string::npos);
    display.Key(GLFW_KEY_GRAVE_ACCENT);
    CHECK(!display.console->IsOpen());
    CHECK(!display.console->IsCapturingInput());
    CHECK(display.CaptureRenderedText().find("floating-visibility-marker") == std::string::npos);

    display.console->Open();
    display.Frames();
    CHECK(display.console->IsCapturingInput());
    auto& inputOutput = ImGui::GetIO();
    const auto& style = ImGui::GetStyle();
    const float halfButtonSize = ImGui::GetFontSize() * 0.5f;
    inputOutput.AddMousePosEvent(window->Pos.x + window->Size.x - style.FramePadding.x - halfButtonSize,
        window->Pos.y + style.FramePadding.y + halfButtonSize);
    display.Frame();
    inputOutput.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    display.Frame();
    inputOutput.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    display.Frame();
    CHECK(!display.console->IsOpen());
    CHECK(!display.console->IsCapturingInput());
    CHECK(display.CaptureRenderedText().find("floating-visibility-marker") == std::string::npos);
    display.renderer.applicationFocusPending = true;
    display.Frames();
    display.Type("application after floating close");
    display.Frames();
    CHECK(std::string(display.renderer.applicationInput.data()) == "application after floating close");

    display.console->Open();
    display.Frames();
    CHECK(display.console->IsOpen());
    CHECK(display.CaptureRenderedText().find("floating-visibility-marker") != std::string::npos);
}

static void TestScrollbackEvictionPreservesVisibleText()
{
    DisplayFixture display;
    for (int index = 0; index < 5000; ++index)
    {
        display.console->Print("Retained line %d", index);
    }
    display.Frames();
    display.Key(GLFW_KEY_PAGE_UP);
    display.Frames();
    auto* output = display.Window("/Output_");
    const float previousPosition = output->Scroll.y;
    const float rowHeight = ImGui::GetTextLineHeightWithSpacing();
    for (int index = 0; index < 20; ++index)
    {
        display.console->Print("Appended line %d", index);
    }
    display.Frames();
    CHECK(std::abs(output->Scroll.y - (previousPosition - 20.0f * rowHeight)) < 1.0f);
    CHECK(output->Scroll.y < output->ScrollMax.y - 10.0f);
}

static void TestDeferredKeyReleaseBetweenFrames()
{
    ConsoleVariable first("deferredReleaseAlpha", "1", ConsoleVariableFlags::Integer, "Alpha");
    ConsoleVariable second("deferredReleaseBeta", "2", ConsoleVariableFlags::Integer, "Beta");
    DisplayFixture display;
    display.Type("deferredRelease");
    display.Frames();
    display.Key(GLFW_KEY_TAB);
    display.Frames();
    CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_TAB, 0, GLFW_PRESS, 0));
    CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_LEFT, 0, GLFW_PRESS, 0));
    display.Frame();
    CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_LEFT, 0, GLFW_RELEASE, 0));
    CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_TAB, 0, GLFW_RELEASE, 0));
    display.Frames();
    CHECK(!ImGui::IsKeyDown(ImGuiKey_LeftArrow));
    CHECK(!ImGui::IsKeyDown(ImGuiKey_Tab));
    CHECK(display.Input() == "deferredReleaseAlpha");
    const int cursorPosition = GImGui->InputTextState.GetCursorPos();
    CHECK(cursorPosition == int(display.Input().size()) - 1);
    display.Frames(60);
    CHECK(GImGui->InputTextState.GetCursorPos() == cursorPosition);
    CHECK(ConsoleManager::Get().GetQueuedCommandCount() == 0);
}

static void TestInputTrickleRestoration()
{
    for (const bool originalTrickleValue : { false, true })
    {
        DisplayFixture display(true, false);
        auto& inputOutput = ImGui::GetIO();
        inputOutput.ConfigInputTrickleEventQueue = originalTrickleValue;
        display.Key(GLFW_KEY_GRAVE_ACCENT);
        display.Frames();
        CHECK(inputOutput.ConfigInputTrickleEventQueue);
        display.Key(GLFW_KEY_GRAVE_ACCENT);
        display.Frames(20);
        CHECK(!display.console->IsCapturingInput());
        CHECK(inputOutput.ConfigInputTrickleEventQueue == originalTrickleValue);

        display.Key(GLFW_KEY_GRAVE_ACCENT);
        display.Frames();
        CHECK(inputOutput.ConfigInputTrickleEventQueue);
        display.renderer.DetachConsole();
        CHECK(inputOutput.ConfigInputTrickleEventQueue == originalTrickleValue);
    }
}

static void TestClosingDropsDeferredActions()
{
    DisplayFixture display;
    display.Type("echo deferred submission");
    display.Frames();
    CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0));
    CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_ENTER, 0, GLFW_PRESS, 0));
    display.Frame();
    CHECK(!display.console->IsOpen());
    CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_ESCAPE, 0, GLFW_RELEASE, 0));
    CHECK(display.renderer.KeyboardUpdate(GLFW_KEY_ENTER, 0, GLFW_RELEASE, 0));
    display.Frames(20);
    CHECK(!display.console->IsCapturingInput());
    CHECK(!ImGui::IsKeyDown(ImGuiKey_Enter));
    CHECK(ConsoleManager::Get().GetQueuedCommandCount() == 0);
}

static void TestPendingScrollDuringEviction()
{
    for (const int scrollKey : { GLFW_KEY_PAGE_UP, GLFW_KEY_HOME })
    {
        DisplayFixture display;
        for (int index = 0; index < 5000; ++index)
        {
            display.console->Print("Streaming retained line %d", index);
        }
        display.Frames();
        auto* output = display.Window("/Output_");
        const float initialPosition = output->Scroll.y;
        const float rowHeight = ImGui::GetTextLineHeightWithSpacing();
        const float pageHeight = output->Size.y * 0.85f;
        display.Key(scrollKey, scrollKey == GLFW_KEY_HOME ? GLFW_MOD_CONTROL : 0);
        display.Frame();
        display.Frame();
        CHECK(output->ScrollTarget.y < initialPosition - 1.0f);
        for (int index = 0; index < 20; ++index)
        {
            display.console->Print("Streaming new line %d", index);
        }
        display.Frame();
        display.Frames();
        const float expectedPosition = scrollKey == GLFW_KEY_HOME ? 0.0f
            : initialPosition - pageHeight - 20.0f * rowHeight;
        CHECK(std::abs(output->Scroll.y - expectedPosition) < 1.0f);
    }
}

static void CheckRenderedOnce(const std::string& rendered, const std::string& marker)
{
    const auto first = rendered.find(marker);
    CHECK(first != std::string::npos);
    CHECK(rendered.find(marker, first + marker.size()) == std::string::npos);
}

static void TestFullLengthCommandOutput()
{
    DisplayFixture display;
    const std::string warning = "Long warning: " + std::string(6000, 'w') + " warning suffix";
    display.console->Print(std::string_view(warning), donut::log::Severity::Warning);
    CHECK(display.CaptureRenderedText().find(warning) != std::string::npos);
    display.console->ClearLog();

    const std::string description = "Variable description: " + std::string(6000, 'd') + " description suffix";
    ConsoleVariable variable("displayLongDescription", "enabled", ConsoleVariableFlags::String, description.c_str());
    CHECK(ConsoleManager::Get().Submit("displayLongDescription"));
    const auto results = ConsoleManager::Get().ProcessQueuedCommands();
    CHECK(results.size() == 1);
    CHECK(results.front().status);
    CHECK(results.front().output.find(description) != std::string::npos);
    CheckRenderedOnce(display.CaptureRenderedText(), description);
}

class DirectDisplayFixture
{
public:
    HeadlessDeviceManager deviceManager;
    HeadlessRenderer renderer{ &deviceManager };
    std::shared_ptr<ImGui_Console> console;

    explicit DirectDisplayFixture(const ImGui_Console::Options& options = {})
    {
        auto& inputOutput = ImGui::GetIO();
        inputOutput.IniFilename = nullptr;
        inputOutput.DisplaySize = ImVec2(900.0f, 720.0f);
        inputOutput.DeltaTime = 1.0f / 60.0f;
        inputOutput.Fonts->AddFontDefault();
        inputOutput.Fonts->Build();
        SelectConsole(std::make_shared<ImGui_Console>(std::make_shared<Interpreter>(), options));
    }

    void Frame()
    {
        ImGui::NewFrame();
        console->Render();
        ImGui::Render();
    }

    void Frames(int count = 4)
    {
        for (int index = 0; index < count; ++index)
        {
            Frame();
        }
    }

    void SelectConsole(std::shared_ptr<ImGui_Console> selected)
    {
        ImGui::ClearActiveID();
        console = std::move(selected);
        console->Open();
        Frames();
        auto* window = ImGui::FindWindowByName("Console");
        CHECK(window != nullptr);
        ImGui::FocusWindow(window);
        ImGui::ActivateItemByID(window->GetID("##ConsoleInput"));
        GImGui->NavNextActivateFlags = ImGuiActivateFlags_PreferInput;
        Frames();
    }

    void Submit(const char* text)
    {
        ImGui::GetIO().AddInputCharactersUTF8(text);
        Frames();
        CHECK(std::string(GImGui->InputTextState.TextA.Data, size_t(GImGui->InputTextState.TextLen)) == text);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
        Frame();
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
        Frames();
        CHECK(GImGui->InputTextState.TextLen == 0);
    }

    std::string CaptureRenderedText()
    {
        ImGui::NewFrame();
        ImGui::LogToBuffer();
        console->Render();
        const std::string text(GImGui->LogBuffer.begin(), GImGui->LogBuffer.end());
        ImGui::LogFinish();
        ImGui::Render();
        return text;
    }
};

static void TestStandaloneFloatingVisibility()
{
    DirectDisplayFixture display;
    display.console->Close();
    display.Frame();
    auto* window = ImGui::FindWindowByName("Console");
    CHECK(window != nullptr && window->Active);
    CHECK(!window->HasCloseButton);

    bool open = false;
    ImGui::NewFrame();
    display.console->Render(&open);
    ImGui::Render();
    CHECK(!window->Active);
    open = true;
    ImGui::NewFrame();
    display.console->Render(&open);
    ImGui::Render();
    CHECK(window->Active && window->HasCloseButton);
    CHECK(open);
}

static void TestDisabledAutoScroll(bool queuedExecution)
{
    auto& manager = ConsoleManager::Get();
    size_t callbacks = 0;
    ScopedCommandRegistration command("disabledAutoScrollCommand", "Return output without moving the reader.",
        [&](const Command::Args&)
        {
            ++callbacks;
            return Command::Result{ true, "disabled-auto-scroll-result" };
        });
    DirectDisplayFixture display;
    ImGui_Console::Options options;
    options.auto_scroll = false;
    options.scroll_to_bottom = true;
    options.capture_log = false;
    options.show_info = true;
    options.queuedExecution = queuedExecution;
    auto console = std::make_shared<ImGui_Console>(std::make_shared<Interpreter>(), options);
    for (int index = 0; index < 120; ++index)
    {
        console->Print("Retained scrollback line %d", index);
    }
    display.SelectConsole(std::move(console));
    ImGuiWindow* output = nullptr;
    for (auto* window : GImGui->Windows)
    {
        if (std::strstr(window->Name, "/Output_"))
        {
            output = window;
            break;
        }
    }
    CHECK(output != nullptr && output->ScrollMax.y > 0.0f);
    CHECK(std::abs(output->Scroll.y - output->ScrollMax.y) < 1.0f);
    const float initialPosition = output->Scroll.y;
    display.console->Print("Output after the initial one-shot scroll");
    display.Frames();
    CHECK(std::abs(output->Scroll.y - initialPosition) < 1.0f);
    CHECK(output->ScrollMax.y > initialPosition + 1.0f);

    auto pressKey = [&](ImGuiKey key, bool controlDown = false)
    {
        auto& inputOutput = ImGui::GetIO();
        inputOutput.AddKeyEvent(ImGuiMod_Ctrl, controlDown);
        inputOutput.AddKeyEvent(key, true);
        display.Frame();
        inputOutput.AddKeyEvent(key, false);
        inputOutput.AddKeyEvent(ImGuiMod_Ctrl, false);
        display.Frames();
    };
    pressKey(ImGuiKey_PageUp);
    CHECK(output->Scroll.y > 0.0f && output->Scroll.y < output->ScrollMax.y - 10.0f);
    const float readerPosition = output->Scroll.y;
    display.Submit("disabledAutoScrollCommand");
    CHECK(std::abs(output->Scroll.y - readerPosition) < 1.0f);
    if (queuedExecution)
    {
        CHECK(callbacks == 0 && manager.GetQueuedCommandCount() == 1);
        const auto results = manager.ProcessQueuedCommands();
        CHECK(results.size() == 1 && results.front().status);
        display.Frames();
    }
    CHECK(callbacks == 1 && manager.GetQueuedCommandCount() == 0);
    CheckRenderedOnce(display.CaptureRenderedText(), "disabled-auto-scroll-result");
    CHECK(std::abs(output->Scroll.y - readerPosition) < 1.0f);
    display.console->Print("Output arriving while reading older lines");
    display.Frames();
    CHECK(std::abs(output->Scroll.y - readerPosition) < 1.0f);

    pressKey(ImGuiKey_End, true);
    CHECK(std::abs(output->Scroll.y - output->ScrollMax.y) < 1.0f);
    const float endPosition = output->Scroll.y;
    display.console->Print("Output after the manual End action");
    display.Frames();
    CHECK(std::abs(output->Scroll.y - endPosition) < 1.0f);
    CHECK(output->ScrollMax.y > endPosition + 1.0f);
}

static void TestLegacyDisplayExecution()
{
    auto& manager = ConsoleManager::Get();
    CHECK(manager.GetExecutionMode() == ConsoleExecutionMode::Legacy);
    ConsoleVariable value("displayPolicyValue", "0", ConsoleVariableFlags::Integer);
    size_t callbacks = 0;
    ScopedCommandRegistration command("displayPolicyMutate", "Update state from console input.",
        [&](const Command::Args&)
        {
            ++callbacks;
            CHECK(value.AssignInteger(static_cast<int>(callbacks), VariableState::DonutConsole));
            return Command::Result{ true, "legacy-result-marker" };
        });
    {
        DirectDisplayFixture display;
        display.Submit("displayPolicyMutate");
        CHECK(callbacks == 1 && value.GetInteger() == 1);
        CHECK(manager.GetQueuedCommandCount() == 0);
        CheckRenderedOnce(display.CaptureRenderedText(), "legacy-result-marker");
        display.Submit("displayPolicyMissing");
        CheckRenderedOnce(display.CaptureRenderedText(), "no console object with name 'displayPolicyMissing' found");
        CHECK(callbacks == 1 && manager.GetQueuedCommandCount() == 0);
    }
    ImGui_Console::Options options;
    options.show_info = false;
    DirectDisplayFixture display(options);
    display.Submit("displayPolicyMutate");
    CHECK(callbacks == 2 && value.GetInteger() == 2);
    CHECK(manager.GetQueuedCommandCount() == 0);
    CheckRenderedOnce(display.CaptureRenderedText(), "legacy-result-marker");
}

static void TestQueuedDisplayExecution()
{
    auto& manager = ConsoleManager::Get();
    CHECK(manager.SetExecutionModeDefault(ConsoleExecutionMode::Queued));
    ConsoleVariable value("displayPolicyValue", "0", ConsoleVariableFlags::Integer);
    size_t callbacks = 0;
    ScopedCommandRegistration command("displayPolicyMutate", "Update state from console input.",
        [&](const Command::Args&)
        {
            ++callbacks;
            CHECK(value.AssignInteger(7, VariableState::DonutConsole));
            return Command::Result{ true, "queued-result-marker" };
        });
    DirectDisplayFixture display;
    display.Submit("displayPolicyMutate");
    CHECK(callbacks == 0 && value.GetInteger() == 0);
    CHECK(manager.GetQueuedCommandCount() == 0);
    CheckRenderedOnce(display.CaptureRenderedText(), "Immediate console execution is disabled");
    ImGui_Console::Options options;
    options.queuedExecution = true;
    options.show_info = true;
    display.SelectConsole(std::make_shared<ImGui_Console>(std::make_shared<Interpreter>(), options));
    display.Submit("displayPolicyMutate");
    CHECK(callbacks == 0 && value.GetInteger() == 0);
    CHECK(manager.GetQueuedCommandCount() == 1);
    CHECK(display.CaptureRenderedText().find("queued-result-marker") == std::string::npos);
    const auto results = manager.ProcessQueuedCommands();
    CHECK(results.size() == 1 && results.front().status);
    CHECK(callbacks == 1 && value.GetInteger() == 7);
    CHECK(manager.GetQueuedCommandCount() == 0);
    CheckRenderedOnce(display.CaptureRenderedText(), "queued-result-marker");
}

static void TestAutomaticQueuedDisplayResults()
{
    auto& manager = ConsoleManager::Get();
    const std::string success = "Queued success: " + std::string(6000, 's') + " success suffix";
    const std::string failure = "Queued failure: " + std::string(6000, 'f') + " failure suffix";
    ScopedCommandRegistration command("displayAutomaticResult", "Return full output with its completion status.",
        [&](const Command::Args& arguments)
        {
            const bool status = arguments.at(1) == "success";
            return Command::Result{ status, status ? success : failure };
        });
    std::vector<std::string> logs;
    auto logSubscription = donut::log::Observe([&](donut::log::Severity, const char* message)
    {
        logs.emplace_back(message);
    });
    for (const bool captureLog : { false, true })
    {
        ImGui_Console::Options options;
        options.capture_log = captureLog;
        options.queuedExecution = true;
        options.show_info = true;
        DirectDisplayFixture display(options);
        CHECK(manager.Submit("displayAutomaticResult success; displayAutomaticResult failure"));
        const auto results = manager.ProcessQueuedCommands();
        CHECK(results.size() == 2);
        CHECK(results[0].status && results[0].output == success);
        CHECK(!results[1].status && results[1].output == failure);
        const auto rendered = display.CaptureRenderedText();
        CheckRenderedOnce(rendered, success);
        CheckRenderedOnce(rendered, failure);
        CHECK(logs.empty());
    }
    for (const bool showInfo : { false, true })
    {
        ImGui_Console::Options options;
        options.capture_log = false;
        options.queuedExecution = true;
        options.show_info = showInfo;
        options.show_warnings = !showInfo;
        DirectDisplayFixture display(options);
        CHECK(manager.Submit("displayAutomaticResult success; displayAutomaticResult failure"));
        CHECK(manager.ProcessQueuedCommands().size() == 2);
        const auto rendered = display.CaptureRenderedText();
        CheckRenderedOnce(rendered, showInfo ? success : failure);
        CHECK(rendered.find(showInfo ? failure : success) == std::string::npos);
    }
}

static void TestQueuedDisplayLifetime()
{
    auto& manager = ConsoleManager::Get();
    DisplayFixture display(false);
    CHECK(manager.Submit("echo detached-result-marker"));
    display.renderer.DetachConsole();
    CHECK(manager.ProcessQueuedCommands().size() == 1);
    display.renderer.AttachConsole(display.console);
    display.console->Open();
    display.Frames();
    CHECK(display.CaptureRenderedText().find("detached-result-marker") == std::string::npos);
    CHECK(manager.Submit("echo reattached-result-marker"));
    CHECK(manager.ProcessQueuedCommands().size() == 1);
    CheckRenderedOnce(display.CaptureRenderedText(), "reattached-result-marker");

    display.console->ClearLog();
    display.renderer.AttachConsole(display.console);
    display.renderer.AttachConsole(display.console);
    display.console->Open();
    display.Frames();
    CHECK(manager.Submit("echo repeated-attachment-marker"));
    CHECK(manager.ProcessQueuedCommands().size() == 1);
    CheckRenderedOnce(display.CaptureRenderedText(), "repeated-attachment-marker");

    CHECK(manager.Submit("echo destroyed-result-marker"));
    const std::weak_ptr<ImGui_Console> destroyed = display.console;
    display.renderer.DetachConsole();
    display.console.reset();
    CHECK(destroyed.expired());
    CHECK(manager.ProcessQueuedCommands().size() == 1);
    ImGui_Console::Options options;
    options.capture_log = false;
    options.queuedExecution = true;
    options.show_info = true;
    display.console = std::make_shared<ImGui_Console>(std::make_shared<Interpreter>(), options);
    display.renderer.AttachConsole(display.console);
    display.console->Open();
    display.Frames();
    CHECK(display.CaptureRenderedText().find("destroyed-result-marker") == std::string::npos);
    CHECK(manager.Submit("echo replacement-result-marker"));
    CHECK(manager.ProcessQueuedCommands().size() == 1);
    CheckRenderedOnce(display.CaptureRenderedText(), "replacement-result-marker");
}

static void TestMultipleQueuedDisplays()
{
    auto& manager = ConsoleManager::Get();
    ImGui_Console::Options options;
    options.queuedExecution = true;
    options.show_info = true;
    DirectDisplayFixture display(options);
    auto first = display.console;
    auto second = std::make_shared<ImGui_Console>(std::make_shared<Interpreter>(), options);
    CHECK(manager.Submit("echo shared-display-result-marker"));
    const auto results = manager.ProcessQueuedCommands();
    CHECK(results.size() == 1 && results.front().status);
    CheckRenderedOnce(display.CaptureRenderedText(), "shared-display-result-marker");
    display.SelectConsole(second);
    CheckRenderedOnce(display.CaptureRenderedText(), "shared-display-result-marker");
    display.SelectConsole(first);
    CheckRenderedOnce(display.CaptureRenderedText(), "shared-display-result-marker");
}

static void TestCompatibilityDisplayExecution()
{
    auto& manager = ConsoleManager::Get();
    CHECK(manager.SetExecutionModeDefault(ConsoleExecutionMode::Compatibility));
    ConsoleVariable value("displayPolicyValue", "0", ConsoleVariableFlags::Integer);
    ScopedCommandRegistration command("displayCompatibilityResult", "Return output through the selected API.",
        [](const Command::Args&)
        {
            return Command::Result{ true, "compatibility-result-marker" };
        });
    DirectDisplayFixture display;
    auto immediate = display.console;
    display.Submit("displayPolicyValue 1");
    CHECK(value.GetInteger() == 1 && manager.GetQueuedCommandCount() == 0);
    ImGui_Console::Options options;
    options.queuedExecution = true;
    options.show_info = true;
    auto queued = std::make_shared<ImGui_Console>(std::make_shared<Interpreter>(), options);
    display.SelectConsole(queued);
    display.Submit("displayPolicyValue 2");
    CHECK(value.GetInteger() == 1 && manager.GetQueuedCommandCount() == 1);
    display.SelectConsole(immediate);
    display.Submit("displayPolicyValue 3");
    CHECK(value.GetInteger() == 3 && manager.GetQueuedCommandCount() == 1);
    const auto results = manager.ProcessQueuedCommands();
    CHECK(results.size() == 1 && results.front().status);
    CHECK(value.GetInteger() == 2 && manager.GetQueuedCommandCount() == 0);
    display.Submit("displayPolicyValue 4");
    CHECK(value.GetInteger() == 4 && manager.GetQueuedCommandCount() == 0);
    CHECK(value.GetState().setby == VariableState::DonutConsole && !value.WasSetFromCommandLine());
    display.Submit("displayCompatibilityResult");
    CheckRenderedOnce(display.CaptureRenderedText(), "compatibility-result-marker");
    immediate->ClearLog();
    display.SelectConsole(queued);
    CHECK(display.CaptureRenderedText().find("compatibility-result-marker") == std::string::npos);
    display.Submit("displayCompatibilityResult");
    CHECK(manager.ProcessQueuedCommands().size() == 1);
    CheckRenderedOnce(display.CaptureRenderedText(), "compatibility-result-marker");
    display.SelectConsole(immediate);
    CHECK(display.CaptureRenderedText().find("compatibility-result-marker") == std::string::npos);
}

static void TestDeferredDisplayLifecycle(ConsoleExecutionMode mode)
{
    auto& manager = ConsoleManager::Get();
    CHECK(manager.SetExecutionModeDefault(mode));
    donut::core::CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    CHECK(lifecycle.BeginFrame(1));
    const auto previousLogger = donut::log::GetCallback();
    donut::log::SetCallback([](donut::log::Severity, const char*) {});
    std::atomic<size_t> immediateLogs{ 0 };
    auto immediateObserver = donut::log::Observe([&](donut::log::Severity, const char*)
    {
        immediateLogs.fetch_add(1, std::memory_order_relaxed);
    });

    ImGui_Console::Options options;
    options.queuedExecution = true;
    options.show_info = true;
    options.deferredCallbacks = std::make_shared<donut::core::DeferredCallbackScope>(lifecycle);
    DirectDisplayFixture display(options);
    display.renderer.AttachConsole(display.console);
    const auto revision = manager.GetRegistryRevision();
    display.renderer.AttachConsole(display.console);
    display.renderer.AttachConsole(display.console);
    CHECK(manager.GetRegistryRevision() == revision);

    std::thread worker([]
    {
        donut::log::info("deferred-worker-log-marker");
    });
    worker.join();
    CHECK(immediateLogs.load(std::memory_order_relaxed) == 1);
    CHECK(display.CaptureRenderedText().find("deferred-worker-log-marker") == std::string::npos);
    CHECK(donut::log::ProcessDeferredMessages(lifecycle) == 1);
    CheckRenderedOnce(display.CaptureRenderedText(), "deferred-worker-log-marker");
    CHECK(donut::log::ProcessDeferredMessages(lifecycle) == 0);

    CHECK(manager.Submit("echo deferred-result-marker"));
    CHECK(manager.ProcessQueuedCommands().size() == 1);
    CheckRenderedOnce(display.CaptureRenderedText(), "deferred-result-marker");
    CHECK(manager.Submit("echo before-first-clear; clear; echo before-second-clear; clear; echo after-last-clear"));
    CHECK(manager.ProcessQueuedCommands().size() == 5);
    const auto cleared = display.CaptureRenderedText();
    CHECK(cleared.find("deferred-worker-log-marker") == std::string::npos);
    CHECK(cleared.find("before-first-clear") == std::string::npos);
    CHECK(cleared.find("before-second-clear") == std::string::npos);
    CheckRenderedOnce(cleared, "after-last-clear");

    // Clear affects delivered display output, not messages still in the producer queue.
    donut::log::info("queued-before-clear-marker");
    CHECK(manager.Submit("clear; echo delivered-after-clear-marker"));
    CHECK(manager.ProcessQueuedCommands().size() == 2);
    const auto beforeDelivery = display.CaptureRenderedText();
    CHECK(beforeDelivery.find("queued-before-clear-marker") == std::string::npos);
    CheckRenderedOnce(beforeDelivery, "delivered-after-clear-marker");
    CHECK(donut::log::ProcessDeferredMessages(lifecycle) == 1);
    const auto afterDelivery = display.CaptureRenderedText();
    CheckRenderedOnce(afterDelivery, "queued-before-clear-marker");
    CheckRenderedOnce(afterDelivery, "delivered-after-clear-marker");

    if (mode == ConsoleExecutionMode::Compatibility)
    {
        size_t legacyCalls = 0;
        ScopedCommandRegistration legacy("legacyAlongsideDeferredDisplay", "Keep immediate execution available.",
            [&](const Command::Args&)
            {
                ++legacyCalls;
                return Command::Result{ true, {} };
            });
        Interpreter interpreter;
        CHECK(interpreter.Execute("legacyAlongsideDeferredDisplay").status);
        CHECK(legacyCalls == 1);
    }

    const std::weak_ptr<ImGui_Console> retired = display.console;
    CHECK(manager.RegisterDeferredCommand(*options.deferredCallbacks,
        { "retireDeferredDisplay", "Retire the display while its callback is executing.",
        [&](const Command::Args&)
        {
            CHECK(ImGui_Console::Retire(display.console));
            display.renderer.DetachConsole();
            display.console.reset();
            return Command::Result{ true, {} };
        } }));
    CHECK(manager.Submit("retireDeferredDisplay; echo retirement-frame-output; clear"));
    const auto retirementResults = manager.ProcessQueuedCommands();
    CHECK(retirementResults.size() == 3);
    for (const auto& result : retirementResults)
    {
        CHECK(result.status);
    }
    CHECK(!retired.expired());
    CHECK(lifecycle.BeginFrame(1));
    CHECK(manager.FindCommand("clear") != nullptr);
    CHECK(manager.Submit("clear"));
    const auto sameFrameResults = manager.ProcessQueuedCommands();
    CHECK(sameFrameResults.size() == 1);
    CHECK(sameFrameResults.front().status);
    CHECK(!retired.expired());
    CHECK(lifecycle.BeginFrame(2));
    CHECK(retired.expired());
    CHECK(manager.FindCommand("clear") == nullptr);
    CHECK(manager.FindCommand("retireDeferredDisplay") == nullptr);

    for (uint64_t iteration = 0; iteration < 32; ++iteration)
    {
        options.deferredCallbacks = std::make_shared<donut::core::DeferredCallbackScope>(lifecycle);
        display.SelectConsole(std::make_shared<ImGui_Console>(std::make_shared<Interpreter>(), options));
        display.renderer.AttachConsole(display.console);
        std::vector<std::thread> producers;
        for (size_t producer = 0; producer < 4; ++producer)
        {
            producers.emplace_back([producer]
            {
                for (size_t message = 0; message < 8; ++message)
                {
                    donut::log::info("display-stress-%zu-%zu-marker", producer, message);
                }
            });
        }
        for (auto& producer : producers)
        {
            producer.join();
        }
        CHECK(donut::log::ProcessDeferredMessages(lifecycle) == 32);
        const auto rendered = display.CaptureRenderedText();
        for (size_t producer = 0; producer < 4; ++producer)
        {
            for (size_t message = 0; message < 8; ++message)
            {
                CheckRenderedOnce(rendered, "display-stress-" + std::to_string(producer)
                    + "-" + std::to_string(message) + "-marker");
            }
        }
        const std::weak_ptr<ImGui_Console> previous = display.console;
        CHECK(ImGui_Console::Retire(display.console));
        display.renderer.DetachConsole();
        display.console.reset();
        CHECK(!previous.expired());
        CHECK(lifecycle.BeginFrame(iteration + 3));
        CHECK(previous.expired());
        CHECK(manager.FindCommand("clear") == nullptr);
    }

    options.deferredCallbacks = std::make_shared<donut::core::DeferredCallbackScope>(lifecycle);
    display.SelectConsole(std::make_shared<ImGui_Console>(std::make_shared<Interpreter>(), options));
    display.renderer.AttachConsole(display.console);
    const std::weak_ptr<ImGui_Console> shutdownOwner = display.console;
    CHECK(ImGui_Console::Retire(display.console));
    display.renderer.DetachConsole();
    display.console.reset();
    CHECK(!shutdownOwner.expired());
    CHECK(lifecycle.Flush());
    CHECK(shutdownOwner.expired());
    CHECK(manager.FindCommand("clear") == nullptr);
    immediateObserver.Reset();
    donut::log::SetCallback(previousLogger);
}

int main(int argumentCount, char** arguments)
{
    donut::log::ConsoleApplicationMode();
    try
    {
        CHECK(donut::engine::console::ConsoleManager::Get().InitializeProcessingThread());
        const std::string scenario = argumentCount > 1 ? arguments[1] : "input";
        if (scenario == "deferred-display" || scenario == "deferred-display-compatibility")
        {
            TestDeferredDisplayLifecycle(scenario == "deferred-display"
                ? ConsoleExecutionMode::Queued : ConsoleExecutionMode::Compatibility);
            return 0;
        }
        if (scenario == "legacy-display")
        {
            TestLegacyDisplayExecution();
            TestDisabledAutoScroll(false);
            return 0;
        }
        if (scenario == "queued-display")
        {
            TestQueuedDisplayExecution();
            TestDisabledAutoScroll(true);
            return 0;
        }
        if (scenario == "compatibility-display")
        {
            TestCompatibilityDisplayExecution();
            TestDisabledAutoScroll(false);
            TestDisabledAutoScroll(true);
            return 0;
        }
        CHECK(scenario == "input");
        CHECK(ConsoleManager::Get().SetExecutionModeDefault(ConsoleExecutionMode::Queued));
        TestCompactCompletionGeometry();
        TestScrollbarDragPreservesReaderPosition();
        TestDeferredKeyReleaseBetweenFrames();
        TestInputTrickleRestoration();
        TestClosingDropsDeferredActions();
        TestPendingScrollDuringEviction();
        TestCompletionAndNavigation();
        TestCaseInsensitiveCommonPrefix();
        TestHistoryAndScrollIsolation();
        TestMetadataAndRemoval();
        TestCameraCancellation();
        TestAttachedDisplayCommandCompletion();
        TestAttachedDisplaySubmissionAndOrdering();
        TestToggleUnicodeSuppression();
        TestToggleSuppressionBoundaries();
        TestCustomToggleTextSuppression();
        TestActualOutputScrollingAndOverlayOrder();
        TestLongCompletionDescriptionGeometry();
        TestCaptureTransferAndModifierCancellation();
        TestRolloverOrderingAndFloatingOwnership();
        TestAttachedFloatingVisibility();
        TestStandaloneFloatingVisibility();
        TestScrollbackEvictionPreservesVisibleText();
        TestFullLengthCommandOutput();
        TestAutomaticQueuedDisplayResults();
        TestQueuedDisplayLifetime();
        TestMultipleQueuedDisplays();
    }
    catch (const std::exception& exception)
    {
        std::fprintf(stderr, "%s\n", exception.what());
        return 1;
    }
    return 0;
}
