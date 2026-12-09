/* ==================================================================== */
/*                                                                      */
/*  Module Name: main.cpp                                               */
/*  Description: CLI driver and entry point for smpeq.                  */
/*               Parses flags, resolves CSI and zone scope, builds      */
/*               GIMAPI filters, and dispatches queries to output.      */
/*                                                                      */
/* ==================================================================== */

#include "gimapi.hpp"
#include "filter.hpp"
#include "output.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

/* Version and doc directory are injected at compile time by the Makefile. */
#ifndef SMPEQ_VERSION
#error "SMPEQ_VERSION must be defined by the Makefile"
#endif

#ifndef SMPEQ_DOCDIR
#define SMPEQ_DOCDIR "/usr/local/share/smpeq"
#endif

namespace {
    
    /* Print a minimal one-line usage hint; full documentation lives in docs/. */
    void print_usage_hint(const char *prog) {
        std::cerr << "Usage: " << (prog ? prog : "smpeq")
                << " [OPTIONS]  (run 'smpeq -h' for full documentation)\n";
    }
    
    /* Print the active SMPEQ_CSI environment variable, or (not set) if unset/empty. */
    void print_active_csi(std::ostream &os) {
        const char *env_csi = std::getenv("SMPEQ_CSI");
        std::string active_csi = (env_csi && env_csi[0] != '\0')
                                    ? to_upper(env_csi)
                                    : "(not set)";
        os << "CSI (SMPEQ_CSI): " << active_csi << "\n";
    }
    
    /* Search standard locations for an external doc/script file and stream it to stdout.
    Search order: $SMPEQ_DOC_DIR -> ./docs -> . -> <bindir>/docs -> <bindir>/../share/smpeq -> SMPEQ_DOCDIR. */
    bool print_doc_file(const std::string &filename, const char *argv0) {
        std::vector<std::string> dirs;
        if (const char *env_doc = std::getenv("SMPEQ_DOC_DIR")) {
            if (env_doc[0] != '\0') dirs.push_back(env_doc);
        }
        dirs.push_back("./docs");
        dirs.push_back(".");
    
        if (argv0 != nullptr) {
            std::string prog(argv0);
            size_t slash = prog.rfind('/');
            if (slash != std::string::npos && slash > 0) {
                std::string bindir = prog.substr(0, slash);
                dirs.push_back(bindir + "/docs");
                dirs.push_back(bindir + "/../share/smpeq");
            }
        }
        dirs.push_back(SMPEQ_DOCDIR);
    
        for (size_t i = 0; i < dirs.size(); ++i) {
            std::string path = dirs[i] + "/" + filename;
            std::ifstream ifs(path.c_str());
            if (ifs.is_open()) {
                std::string line;
                while (std::getline(ifs, line)) {
                    std::cout << line << "\n";
                }
                return true;
            }
        }
    
        std::cerr << "Error: Could not open '" << filename
                << "' (searched $SMPEQ_DOC_DIR, ./docs, ., and " << SMPEQ_DOCDIR << ").\n";
        return false;
    }
    
    /* Return true if argv[i+1] exists and is a value rather than another flag. */
    bool has_next_value(int i, int argc, char *argv[]) {
        return (i + 1 < argc) && (argv[i + 1][0] != '-');
    }
    
    /* Combine GIMAPI filter clauses with logical AND ('&'). */
    void append_filter(std::string &base, const std::string &clause) {
        if (clause.empty()) return;
        if (base.empty()) {
            base = clause;
        } else {
            base += " & " + clause;
        }
    }
    
    /* Expand -z/--zone into concrete ZoneRecords using GLOBALZONE ZONEINDEX.
    Handles omitted -z (all zones + GLOBAL), group selectors (:target/:dlib/:global),
    and explicit zone names. */
    std::vector<ZoneRecord> resolve_zones(GimapiSession &session,
                                        const std::string &csi,
                                        const std::string &zone_arg) {
        std::vector<ZoneRecord> all_zones = session.fetch_zone_index(csi);
        std::vector<ZoneRecord> scoped;
                                        
        if (zone_arg.empty()) {
            /* GLOBALZONE ZONEINDEX often omits GLOBAL itself; append it if absent. */
            bool has_global = false;
            for (size_t i = 0; i < all_zones.size(); ++i) {
                if (all_zones[i].name == "GLOBAL") has_global = true;
                scoped.push_back(all_zones[i]);
            }
            if (!has_global) {
                ZoneRecord gz;
                gz.name = "GLOBAL";
                gz.type = "GLOBAL";
                gz.csi  = csi;
                scoped.push_back(gz);
            }
            return scoped;
        }
    
        if (zone_arg[0] == ':') {
            std::string target_type = zone_arg.substr(1);
            for (size_t i = 0; i < all_zones.size(); ++i) {
                if (all_zones[i].type == target_type) {
                    scoped.push_back(all_zones[i]);
                }
            }
            if (target_type == "GLOBAL" && scoped.empty()) {
                ZoneRecord gz;
                gz.name = "GLOBAL";
                gz.type = "GLOBAL";
                gz.csi  = csi;
                scoped.push_back(gz);
            }
            return scoped;
        }
    
        ZoneRecord single;
        single.name = zone_arg;
        single.type = (zone_arg == "GLOBAL") ? "GLOBAL" : "";
        single.csi  = csi;
        for (size_t i = 0; i < all_zones.size(); ++i) {
            if (all_zones[i].name == zone_arg) {
                single.type = all_zones[i].type;
                break;
            }
        }
        scoped.push_back(single);
        return scoped;
    }
    
}

int main(int argc, char *argv[]) {
    if (argc == 1) {
        print_usage_hint(argv[0]);
        print_active_csi(std::cerr);
        return 0;
    }

    std::string csi;
    std::string zone_arg;
    std::string type_arg;
    std::string entry_arg;
    std::string sourceid_arg;
    std::string raw_filter;

    bool list_zones_mode     = false;
    bool list_types_mode     = false;
    bool list_entries_mode   = false;
    bool list_sourceids_mode = false;
    bool internal_list_zones = false;
    OutputFormat fmt = FORMAT_PIPE;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];

        if (arg == "-h" || arg == "--help") {
            bool ok = print_doc_file("help.txt", argv[0]);
            if (ok) {
                print_active_csi(std::cout);
            }
            return ok ? 0 : 1;
        } else if (arg == "--help-filters") {
            return print_doc_file("filters.txt", argv[0]) ? 0 : 1;
        } else if (arg == "--completion") {
            return print_doc_file("completion.zsh", argv[0]) ? 0 : 1;
        } else if (arg == "-v" || arg == "--version") {
            std::cout << "smpeq version " << SMPEQ_VERSION << "\n";
            GimapiSession session;
            if (session.is_loaded()) {
                std::string ver = session.version();
                if (!ver.empty()) {
                    std::cout << "SMP/E GIMAPI version " << ver << "\n";
                }
            }
            return 0;
        } else if (arg == "--_list-zones") {
            /* Internal helper flag used by Zsh tab completion. */
            internal_list_zones = true;
        } else if (arg == "-c" || arg == "--csi") {
            if (!has_next_value(i, argc, argv)) {
                std::cerr << "Error: " << arg << " requires a CSI dataset name.\n";
                return 1;
            }
            csi = to_upper(argv[++i]);
        } else if (arg == "-z" || arg == "--zone") {
            if (has_next_value(i, argc, argv)) {
                zone_arg = to_upper(argv[++i]);
            } else {
                list_zones_mode = true;
            }
        } else if (arg == "-t" || arg == "--type") {
            if (has_next_value(i, argc, argv)) {
                type_arg = to_upper(argv[++i]);
            } else {
                list_types_mode = true;
            }
        } else if (arg == "-e" || arg == "--entry") {
            if (has_next_value(i, argc, argv)) {
                entry_arg = to_upper(argv[++i]);
            } else {
                list_entries_mode = true;
            }
        } else if (arg == "-s" || arg == "--sourceid") {
            if (has_next_value(i, argc, argv)) {
                sourceid_arg = to_upper(argv[++i]);
            } else {
                list_sourceids_mode = true;
            }
        } else if (arg == "-f" || arg == "--filter") {
            if (!has_next_value(i, argc, argv)) {
                std::cerr << "Error: " << arg << " requires a filter expression.\n";
                return 1;
            }
            raw_filter = argv[++i];
        } else if (arg == "--csv") {
            fmt = FORMAT_CSV;
        } else if (arg == "--json") {
            fmt = FORMAT_JSON;
        } else {
            std::cerr << "Error: Unknown or unexpected argument '" << arg << "'.\n";
            print_usage_hint(argv[0]);
            return 1;
        }
    }

    if (csi.empty()) {
        if (const char *env_csi = std::getenv("SMPEQ_CSI")) {
            csi = to_upper(env_csi);
        }
    }
    if (csi.empty()) {
        std::cerr << "Error: No CSI dataset specified. Use -c <dsn> or set SMPEQ_CSI.\n";
        return 1;
    }

    GimapiSession session;
    if (!session.is_loaded()) {
        std::cerr << "Error: Failed to load GIMAPI (ensure SYS1.MIGLIB is in STEPLIB/LNKLST).\n";
        return 16;
    }

    if (internal_list_zones) {
        std::vector<ZoneRecord> zones = session.fetch_zone_index(csi);
        for (size_t i = 0; i < zones.size(); ++i) {
            std::cout << zones[i].name << "\n";
        }
        return 0;
    }

    if (list_zones_mode) {
        std::vector<ZoneRecord> zones = session.fetch_zone_index(csi);
        print_zones(zones, fmt);
        return 0;
    }

    std::vector<ZoneRecord> scoped_zones = resolve_zones(session, csi, zone_arg);
    if (scoped_zones.empty()) {
        std::cerr << "No matching zones found for '" << zone_arg << "' in " << csi << ".\n";
        return 4;
    }

    /* If -z <zone> was given with no query flags (-t/-e/-s/-f), list entry types. */
    if (!zone_arg.empty() && type_arg.empty() && entry_arg.empty() &&
        sourceid_arg.empty() && raw_filter.empty() &&
        !list_entries_mode && !list_sourceids_mode) {
        list_types_mode = true;
    }

    if (list_types_mode) {
        for (size_t i = 0; i < scoped_zones.size(); ++i) {
            std::vector<TypeCount> types = session.list_types(csi, scoped_zones[i].name, true);
            print_types(scoped_zones[i].name, types, fmt);
        }
        return 0;
    }

    if (list_sourceids_mode) {
        if (zone_arg.empty()) {
            /* Default to GLOBAL when listing SOURCEIDs without an explicit zone. */
            std::vector<std::string> sids = session.list_sourceids(csi, "GLOBAL", true);
            print_sourceids("GLOBAL", sids, fmt);
        } else {
            for (size_t i = 0; i < scoped_zones.size(); ++i) {
                std::vector<std::string> sids = session.list_sourceids(csi, scoped_zones[i].name, true);
                print_sourceids(scoped_zones[i].name, sids, fmt);
            }
        }
        return 0;
    }

    /* Build GIMAPI entry type and compound filter from selectors and -f. */
    std::string ent = type_arg;
    std::string final_filter;

    if (!ent.empty() && ent[0] == ':') {
        /* Shorthand SYSMOD subtype selector (e.g. :ptf -> SYSMOD + SMODTYPE='PTF'). */
        std::string smodtype = ent.substr(1);
        ent = "SYSMOD";
        append_filter(final_filter, "SMODTYPE='" + smodtype + "'");
    }

    if (!sourceid_arg.empty()) {
        if (ent.empty()) ent = "SYSMOD";
        append_filter(final_filter, "SOURCEID='" + sourceid_arg + "'");
    }

    if (!entry_arg.empty()) {
        append_filter(final_filter, "ENAME='" + entry_arg + "'");
    }

    if (!raw_filter.empty()) {
        append_filter(final_filter, translate_friendly_filter(raw_filter));
    }

    if (ent.empty()) {
        ent = "SYSMOD";
    }

    /* When listing entry names (-e with no arg), omit subentries to keep queries fast. */
    std::vector<CsiEntry> results;
    for (size_t i = 0; i < scoped_zones.size(); ++i) {
        session.query_zone(csi, scoped_zones[i].name, ent, "",
                           final_filter, results, true, !list_entries_mode);
    }

    if (results.empty()) {
        if (fmt == FORMAT_JSON) {
            std::cout << "[]\n";
        }
        return 0;
    }

    /* Choose default human-readable layout based on query specificity. */
    OutputFormat effective_fmt = fmt;
    if (fmt == FORMAT_PIPE) {
        if (list_entries_mode) {
            effective_fmt = FORMAT_LIST;
        } else if (!entry_arg.empty() && scoped_zones.size() == 1) {
            effective_fmt = FORMAT_DETAIL;
        }
    }

    std::string ztype = (scoped_zones.size() == 1) ? scoped_zones[0].type : "";
    print_entries(results, effective_fmt, ztype);
    return 0;
}
