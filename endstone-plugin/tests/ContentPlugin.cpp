#include <endstone/plugin/plugin.h>

class ContentFixture : public endstone::Plugin {
public:
    void onEnable() override { getLogger().info("ENDSTONE_MANAGER_PHASE6_NATIVE_READY"); }
};

ENDSTONE_PLUGIN("phase6_fixture", "1.0.0", ContentFixture)
{
    description = "Endstone Manager content installation fixture";
}
