#include <dirent.h>
#include <driver/sdspi_host.h>
#include <esp_vfs_fat.h>
#include <strings.h>
#include <sys/stat.h>

#include "pins.h"
#include "tdeck.h"

namespace {
constexpr char kMount[] = "/sd";

// Mounted only while it is used, so the card can be changed at any time. Never formats, never writes.
class Mount {
public:
    Mount() {
        sdmmc_host_t host = SDSPI_HOST_DEFAULT();
        host.slot = SPI2_HOST;  // shared with the display; only the UI task uses both
        sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
        slot.gpio_cs = static_cast<gpio_num_t>(PIN_SD_CS);
        slot.host_id = SPI2_HOST;
        esp_vfs_fat_mount_config_t c = {};
        c.max_files = 2;
        ok = esp_vfs_fat_sdspi_mount(kMount, &host, &slot, &c, &card) == ESP_OK;
    }
    ~Mount() {
        if (ok) esp_vfs_fat_sdcard_unmount(kMount, card);
    }
    bool ok;

private:
    sdmmc_card_t *card = nullptr;
};
}  // namespace

namespace SdCard {
bool find(const char *extension, std::vector<std::string> &files) {
    const Mount m;
    if (!m.ok) return false;
    const size_t ext = strlen(extension);
    for (const char *dir : {"", "/wireguard"}) {
        DIR *d = opendir((std::string(kMount) + (*dir ? dir : "/")).c_str());
        if (!d) continue;
        while (const dirent *e = readdir(d)) {
            const size_t n = strlen(e->d_name);
            if (e->d_type == DT_REG && e->d_name[0] != '.' && n > ext && !strcasecmp(e->d_name + n - ext, extension) &&
                files.size() < 30)
                files.push_back(std::string(dir) + "/" + e->d_name);
        }
        closedir(d);
    }
    return true;
}

bool read(const std::string &file, std::string &content, size_t max) {
    const Mount m;
    if (!m.ok) return false;
    FILE *f = fopen((kMount + file).c_str(), "rb");
    if (!f) return false;
    content.resize(max + 1);
    content.resize(fread(&content[0], 1, max + 1, f));
    fclose(f);
    return content.size() <= max;
}
}  // namespace SdCard
