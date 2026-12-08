#include "gimapi.hpp"
#include <cstdio>
#include <cstdlib>

int main(int argc, char *argv[]) {
    const char *csi = (argc > 1) ? argv[1] : std::getenv("SMPEQ_CSI");
    if (!csi || csi[0] == '\0') {
        std::fprintf(stderr, "Usage: %s <CSI_DSN> [ZONE]\n", argv[0]);
        return 1;
    }

    GimapiSession session;
    if (!session.is_loaded()) {
        std::fprintf(stderr, "Failed to fetch GIMAPI\n");
        return 16;
    }

    std::printf("GIMAPI Version: %s\n\n", session.version().c_str());

    std::vector<ZoneRecord> zones = session.fetch_zone_index(csi);
    std::printf("Discovered %zu zones:\n", zones.size());
    for (const auto &z : zones) {
        std::printf("  %-8s | %-7s | %s\n", z.name.c_str(), z.type.c_str(), z.csi.c_str());
    }

    std::string target_zone = (argc > 2) ? to_upper(argv[2]) : "GLOBAL";
    std::vector<CsiEntry> entries;
    int rc = session.query_zone(csi, target_zone, "SYSMOD", "FMID,SMODTYPE", "", entries, true);
    std::printf("\nSYSMOD query in %s: rc=%d, count=%zu (showing up to 5):\n",
                target_zone.c_str(), rc, entries.size());
    for (size_t i = 0; i < entries.size() && i < 5; ++i) {
        const auto *st = entries[i].find_subentry("SMODTYPE");
        std::string smod = (st && !st->empty()) ? st->front() : "-";
        std::printf("  %-8s | %-8s | FMID=%-7s | SMODTYPE=%s\n",
                    entries[i].zone.c_str(), entries[i].name.c_str(),
                    entries[i].find_fmid().c_str(), smod.c_str());
    }

    return 0;
}
