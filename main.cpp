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
#include <map>
#include <sstream>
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

/* Split a comma-separated argument into uppercased, trimmed, deduplicated items. */
void append_csv_list(const std::string &input, std::vector<std::string> &out) {
    size_t start = 0;
    while (start <= input.size()) {
        size_t comma = input.find(',', start);
        std::string token = (comma == std::string::npos)
                                ? input.substr(start)
                                : input.substr(start, comma - start);
        token = to_upper(trim_copy(token));
        if (!token.empty()) {
            bool dup = false;
            for (size_t i = 0; i < out.size(); ++i) {
                if (out[i] == token) {
                    dup = true;
                    break;
                }
            }
            if (!dup) out.push_back(token);
        }
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
}

/* Join a vector of strings with commas for diagnostic messages. */
std::string join_csv(const std::vector<std::string> &items) {
    std::string out;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out += ",";
        out += items[i];
    }
    return out;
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

/* Build a GIMAPI equality or OR-list clause: FIELD='A' or (FIELD='A' | FIELD='B'). */
std::string build_or_filter(const std::string &field,
                            const std::vector<std::string> &values) {
    if (values.empty()) return std::string();
    if (values.size() == 1) {
        return field + "='" + values[0] + "'";
    }
    std::string expr = "(";
    for (size_t i = 0; i < values.size(); ++i) {
        if (i > 0) expr += " | ";
        expr += field + "='" + values[i] + "'";
    }
    expr += ")";
    return expr;
}

/* Add a ZoneRecord to scoped only if its zone name is not already present. */
void add_unique_zone(std::vector<ZoneRecord> &scoped, const ZoneRecord &rec) {
    for (size_t i = 0; i < scoped.size(); ++i) {
        if (scoped[i].name == rec.name) return;
    }
    scoped.push_back(rec);
}

/* Expand -z/--zone list into deduplicated ZoneRecords using GLOBALZONE ZONEINDEX.
   Handles omitted -z (all zones + GLOBAL), group selectors (:target/:dlib/:global),
   and explicit zone names. */
std::vector<ZoneRecord> resolve_zones(GimapiSession &session,
                                      const std::string &csi,
                                      const std::vector<std::string> &zone_args) {
    std::vector<ZoneRecord> all_zones = session.fetch_zone_index(csi);
    std::vector<ZoneRecord> scoped;

    if (zone_args.empty()) {
        /* GLOBALZONE ZONEINDEX often omits GLOBAL itself; append it if absent. */
        for (size_t i = 0; i < all_zones.size(); ++i) {
            add_unique_zone(scoped, all_zones[i]);
        }
        ZoneRecord gz;
        gz.name = "GLOBAL";
        gz.type = "GLOBAL";
        gz.csi  = csi;
        add_unique_zone(scoped, gz);
        return scoped;
    }

    for (size_t z = 0; z < zone_args.size(); ++z) {
        const std::string &zarg = zone_args[z];
        if (zarg[0] == ':') {
            std::string target_type = zarg.substr(1);
            bool matched = false;
            for (size_t i = 0; i < all_zones.size(); ++i) {
                if (all_zones[i].type == target_type) {
                    add_unique_zone(scoped, all_zones[i]);
                    matched = true;
                }
            }
            if (target_type == "GLOBAL" && !matched) {
                ZoneRecord gz;
                gz.name = "GLOBAL";
                gz.type = "GLOBAL";
                gz.csi  = csi;
                add_unique_zone(scoped, gz);
            }
        } else {
            ZoneRecord single;
            single.name = zarg;
            single.type = (zarg == "GLOBAL") ? "GLOBAL" : "";
            single.csi  = csi;
            for (size_t i = 0; i < all_zones.size(); ++i) {
                if (all_zones[i].name == zarg) {
                    single.type = all_zones[i].type;
                    break;
                }
            }
            add_unique_zone(scoped, single);
        }
    }

    return scoped;
}

/* Format live zone progress label for the stderr spinner. */
std::string format_zone_progress(const std::string &zone_name, size_t index, size_t total) {
    std::ostringstream oss;
    oss << "Querying " << zone_name;
    if (total > 1) {
        oss << " (" << (index + 1) << "/" << total << ")";
    }
    oss << "...";
    return oss.str();
}

} // namespace

int main(int argc, char *argv[]) {
    if (argc == 1) {
        print_usage_hint(argv[0]);
        print_active_csi(std::cerr);
        return 0;
    }

    std::string csi;
    std::vector<std::string> zone_args;
    std::vector<std::string> type_args;
    std::vector<std::string> entry_args;
    std::vector<std::string> sourceid_args;
    std::string raw_filter;

    bool list_zones_mode       = false;
    bool list_types_mode       = false;
    bool list_sourceids_mode   = false;
    bool internal_list_zones   = false;
    bool internal_list_entries = false;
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
        } else if (arg == "--_list-entries") {
            /* Internal helper flag used by Zsh tab completion. */
            internal_list_entries = true;
        } else if (arg == "-c" || arg == "--csi") {
            if (!has_next_value(i, argc, argv)) {
                std::cerr << "Error: " << arg << " requires a CSI dataset name.\n";
                return 1;
            }
            csi = to_upper(argv[++i]);
        } else if (arg == "-z" || arg == "--zone") {
            if (has_next_value(i, argc, argv)) {
                append_csv_list(argv[++i], zone_args);
            } else {
                list_zones_mode = true;
            }
        } else if (arg == "-t" || arg == "--type") {
            if (has_next_value(i, argc, argv)) {
                append_csv_list(argv[++i], type_args);
            } else {
                list_types_mode = true;
            }
        } else if (arg == "-e" || arg == "--entry") {
            if (!has_next_value(i, argc, argv)) {
                std::cerr << "Error: " << arg << " requires an entry name.\n";
                return 1;
            }
            append_csv_list(argv[++i], entry_args);
        } else if (arg == "-s" || arg == "--sourceid") {
            if (has_next_value(i, argc, argv)) {
                append_csv_list(argv[++i], sourceid_args);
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

    /* If -c <dsn> was given with no query/discovery flags, list cataloged zones. */
    if (!list_zones_mode && !list_types_mode && !list_sourceids_mode &&
        !internal_list_entries && zone_args.empty() && type_args.empty() &&
        entry_args.empty() && sourceid_args.empty() && raw_filter.empty()) {
        list_zones_mode = true;
    }

    if (list_zones_mode) {
        std::vector<ZoneRecord> zones = session.fetch_zone_index(csi);
        print_zones(zones, fmt);
        return 0;
    }

    std::vector<ZoneRecord> scoped_zones = resolve_zones(session, csi, zone_args);
    if (scoped_zones.empty()) {
        std::cerr << "No matching zones found for '" << join_csv(zone_args) << "' in " << csi << ".\n";
        return 4;
    }

    /* If -z <zone(s)> was given with no query flags (-t/-e/-s/-f), list entry types. */
    if (!zone_args.empty() && type_args.empty() && entry_args.empty() &&
        sourceid_args.empty() && raw_filter.empty() &&
        !list_sourceids_mode && !internal_list_entries) {
        list_types_mode = true;
    }

    if (list_sourceids_mode) {
        std::vector<ZoneSourceId> all_sids;
        if (zone_args.empty()) {
            /* Default to GLOBAL when listing SOURCEIDs without an explicit zone. */
            std::string label = format_zone_progress("GLOBAL", 0, 1);
            std::vector<std::string> sids = session.list_sourceids(csi, "GLOBAL", true, label);
            for (size_t j = 0; j < sids.size(); ++j) {
                all_sids.push_back(ZoneSourceId("GLOBAL", sids[j]));
            }
        } else {
            for (size_t i = 0; i < scoped_zones.size(); ++i) {
                std::string label = format_zone_progress(scoped_zones[i].name, i, scoped_zones.size());
                std::vector<std::string> sids = session.list_sourceids(csi, scoped_zones[i].name, true, label);
                for (size_t j = 0; j < sids.size(); ++j) {
                    all_sids.push_back(ZoneSourceId(scoped_zones[i].name, sids[j]));
                }
            }
        }
        print_sourceids(all_sids, fmt);
        return 0;
    }

    /* Build shared filter clauses from -s, -e, and -f. */
    std::string common_filter;
    if (!sourceid_args.empty()) {
        append_filter(common_filter, build_or_filter("SOURCEID", sourceid_args));
    }
    if (!entry_args.empty()) {
        append_filter(common_filter, build_or_filter("ENAME", entry_args));
    }
    if (!raw_filter.empty()) {
        std::string translated = translate_friendly_filter(raw_filter);
        if (!translated.empty() && translated.find('|') != std::string::npos &&
            translated[0] != '(') {
            translated = "(" + translated + ")";
        }
        append_filter(common_filter, translated);
    }

    if (internal_list_entries) {
        if (type_args.empty()) {
            type_args.push_back("*");
        }
        for (size_t z = 0; z < scoped_zones.size(); ++z) {
            for (size_t t = 0; t < type_args.size(); ++t) {
                std::string ent = type_args[t];
                std::string query_filter;
                if (!ent.empty() && ent[0] == ':') {
                    std::string smodtype = ent.substr(1);
                    ent = "SYSMOD";
                    append_filter(query_filter, "SMODTYPE='" + smodtype + "'");
                }
                append_filter(query_filter, common_filter);

                std::vector<CsiEntry> entries;
                session.query_zone(csi, scoped_zones[z].name, ent, "",
                                   query_filter, entries, false, false);
                for (size_t i = 0; i < entries.size(); ++i) {
                    if (!entries[i].name.empty()) {
                        std::cout << entries[i].name << "\n";
                    }
                }
            }
        }
        return 0;
    }

    if (list_types_mode) {
        std::vector<ZoneTypeCount> all_types;
        for (size_t i = 0; i < scoped_zones.size(); ++i) {
            std::string label = format_zone_progress(scoped_zones[i].name, i, scoped_zones.size());
            if (common_filter.empty()) {
                std::vector<TypeCount> types = session.list_types(csi, scoped_zones[i].name, true, label);
                for (size_t j = 0; j < types.size(); ++j) {
                    all_types.push_back(ZoneTypeCount(scoped_zones[i].name,
                                                      types[j].type,
                                                      types[j].count));
                }
            } else {
                std::string ent = sourceid_args.empty() ? "*" : "SYSMOD";
                std::vector<CsiEntry> matched;
                session.query_zone(csi, scoped_zones[i].name, ent, "",
                                   common_filter, matched, true, false, label);
                std::map<std::string, int> counts;
                for (size_t j = 0; j < matched.size(); ++j) {
                    ++counts[matched[j].etype];
                }
                for (std::map<std::string, int>::const_iterator it = counts.begin();
                     it != counts.end(); ++it) {
                    all_types.push_back(ZoneTypeCount(scoped_zones[i].name,
                                                      it->first,
                                                      it->second));
                }
            }
        }
        print_types(all_types, fmt);
        return 0;
    }

    /* Search all entry types when -t is omitted (or SYSMOD when -s is specified). */
    if (type_args.empty()) {
        type_args.push_back(sourceid_args.empty() ? "*" : "SYSMOD");
    }

    std::vector<CsiEntry> results;
    for (size_t z = 0; z < scoped_zones.size(); ++z) {
        std::string label = format_zone_progress(scoped_zones[z].name, z, scoped_zones.size());
        for (size_t t = 0; t < type_args.size(); ++t) {
            std::string ent = type_args[t];
            std::string query_filter;

            if (!ent.empty() && ent[0] == ':') {
                /* Shorthand SYSMOD subtype selector (e.g. :ptf -> SYSMOD + SMODTYPE='PTF'). */
                std::string smodtype = ent.substr(1);
                ent = "SYSMOD";
                append_filter(query_filter, "SMODTYPE='" + smodtype + "'");
            }
            append_filter(query_filter, common_filter);

            session.query_zone(csi, scoped_zones[z].name, ent, "",
                               query_filter, results, true, true, label);
        }
    }

    if (results.empty()) {
        if (fmt == FORMAT_JSON) {
            std::cout << "[]\n";
        }
        return 0;
    }

    /* Show detail card for single-zone, single-match queries; otherwise summary table. */
    OutputFormat effective_fmt = fmt;
    if (fmt == FORMAT_PIPE && entry_args.size() == 1 &&
        scoped_zones.size() == 1 && results.size() == 1) {
        effective_fmt = FORMAT_DETAIL;
    }

    std::string ztype = (scoped_zones.size() == 1) ? scoped_zones[0].type : "";
    print_entries(results, effective_fmt, ztype);
    return 0;
}
