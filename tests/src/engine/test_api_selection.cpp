// Headless command-line selection coverage; no window or native device is created.
#include <donut/app/ApplicationBase.h>
#include <donut/app/DeviceManager.h>
#include <donut/core/log.h>
#include <cstdio>
#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

struct LogMessage
{
    donut::log::Severity severity;
    std::string text;
};

static void check(bool value, const char* description)
{
    if (!value)
        throw std::runtime_error(description);
}

static nvrhi::GraphicsAPI selectApi(std::initializer_list<const char*> args)
{
    return donut::app::GetGraphicsAPIFromCommandLine(int(args.size()), args.begin());
}

static void checkRejected(std::initializer_list<const char*> args, std::vector<LogMessage>& messages)
{
    messages.clear();
    const nvrhi::GraphicsAPI api = selectApi(args);
    check(static_cast<unsigned>(api) == 0, "DX11 selection returns the reserved unsupported API value");
    check(messages.size() == 1 && messages.front().severity == donut::log::Severity::Error
        && messages.front().text == "DX11 is not supported", "DX11 selection reports the explicit error");
    std::unique_ptr<donut::app::DeviceManager> deviceManager(donut::app::DeviceManager::Create(api));
    check(!deviceManager, "unsupported API cannot create a device manager");
}

int main()
{
    const auto originalCallback = donut::log::GetCallback();
    std::vector<LogMessage> messages;
    donut::log::SetCallback([&messages](donut::log::Severity severity, const char* text)
    {
        messages.push_back({ severity, text });
    });

    int result = 0;
    try
    {
        for (const char* flag : { "-dx11", "--dx11", "-d3d11", "--d3d11" })
        {
            checkRejected({ "test", flag }, messages);
            checkRejected({ "test", "-dx12", flag }, messages);
            checkRejected({ "test", flag, "-dx12" }, messages);
            checkRejected({ "test", "-vulkan", flag }, messages);
            checkRejected({ "test", flag, "-vulkan" }, messages);
        }

        messages.clear();
        for (const char* flag : { "-dx12", "--dx12", "-d3d12", "--d3d12" })
            check(selectApi({ "test", flag }) == nvrhi::GraphicsAPI::D3D12, "DX12 selection is preserved");
        for (const char* flag : { "-vk", "--vk", "-vulkan", "--vulkan" })
            check(selectApi({ "test", flag }) == nvrhi::GraphicsAPI::VULKAN, "Vulkan selection is preserved");
#if DONUT_WITH_DX12
        check(selectApi({ "test" }) == nvrhi::GraphicsAPI::D3D12, "DX12 is the default when enabled");
#else
        check(selectApi({ "test" }) == nvrhi::GraphicsAPI::VULKAN, "Vulkan is the default when DX12 is disabled");
#endif
        check(messages.empty(), "supported selection does not log errors");
        std::puts("PASS: legacy API rejection and supported API selection");
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        result = 1;
    }
    donut::log::SetCallback(originalCallback);
    return result;
}
