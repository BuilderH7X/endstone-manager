#include "BridgeRuntime.hpp"
#include "OriginalMod.hpp"

#include <endstone/endstone.hpp>
#include <algorithm>
#include <array>
#include <fstream>

namespace {
class SourceBridgeFixture : public endstone::Plugin {
public:
    void onLoad() override
    {
        const auto &server = getServer();
        if (server.getVersion() != "0.11.17" || server.getMinecraftVersion() != "26.70") {
            getLogger().warning("Source adapter fixture requires Endstone 0.11.17 and Bedrock 26.70.");
            return;
        }
        std::ifstream input(getDataFolder() / "fixture-label.txt", std::ios::binary);
        std::array<char, 65> bytes{};
        input.read(bytes.data(), bytes.size());
        const std::string label(bytes.data(), static_cast<std::size_t>(input.gcount()));
        const bool valid = !label.empty() && label.size() < bytes.size() && std::ranges::all_of(label, [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
                || c == ' ' || c == '.' || c == '-';
        });
        const std::string resolved = valid ? label : "default";
        mod_.load(resolved);
        (void)bridgeHost_.load({{"label", resolved}});
        ready_ = true;
        getLogger().info("Source adapter fixture loaded");
    }

    void onEnable() override
    {
        if (!ready_) return;
        mod_.enable();
        (void)bridgeHost_.enable();
        getLogger().info("Source adapter fixture enabled");
    }

    void onDisable() override
    {
        if (!ready_) return;
        mod_.disable();
        (void)bridgeHost_.disable();
        (void)bridgeHost_.unload();
        getLogger().info("Source adapter fixture disabled");
    }

    bool onCommand(endstone::CommandSender &sender, const endstone::Command &command,
                   const std::vector<std::string> &args) override
    {
        if (command.getName() != "esfixturestatus" || !args.empty()) return false;
        sender.sendMessage(mod_.status());
        return true;
    }

private:
    OriginalMod mod_;
    experimental_bridge::ModLifecycleHost bridgeHost_{"manager_source_fixture", "1.26.70.3"};
    bool ready_ = false;
};
}

ENDSTONE_PLUGIN("manager_source_fixture", "0.1.0", SourceBridgeFixture)
{
    description = "Experimental source adapter test fixture";
    command("esfixturestatus").description("Read the source adapter fixture status.").usages("/esfixturestatus")
        .permissions("manager_source_fixture.status");
    permission("manager_source_fixture.status").default_(endstone::PermissionDefault::Console);
}
