#include "pch.h"
#include "Plugin.h"

#include "HeraldParts.h"


namespace dovah::Herald::detail
{
    // ---- DHR-19: the armory, designs kept across saves --------------------------------------------------------------
    std::filesystem::path ArmoryPath() { return std::filesystem::current_path() / "Data/SKSE/Plugins/DovahHeraldry/Armory.json"; }

    std::string ReadArmoryFile()
    {
        std::ifstream file(ArmoryPath(), std::ios::binary);
        if (!file) return {};
        std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        return text.size() > 1024 * 1024 ? std::string() : text;
    }

    // written beside, then moved over the old file, so a failed write never loses the designs already kept
    bool WriteArmoryFile(const std::string& a_text)
    {
        std::error_code ec;
        std::filesystem::create_directories(ArmoryPath().parent_path(), ec);
        auto tmp = ArmoryPath();
        tmp += ".tmp";
        {
            std::ofstream file(tmp, std::ios::binary | std::ios::trunc);
            if (!file || !(file << a_text) || !file.flush()) {
                logger::warn("armory: could not write {}", PathText(tmp));
                return false;
            }
        }
        std::filesystem::rename(tmp, ArmoryPath(), ec);
        if (ec) logger::warn("armory: could not replace {}: {}", PathText(ArmoryPath()), ec.message());
        return !ec;
    }
}
