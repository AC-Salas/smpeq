/* ==================================================================== */
/*                                                                      */
/*  Module Name: output.cpp                                             */
/*  Description: Presentation layer implementation for smpeq.           */
/*               Operates purely on C++ value types with zero           */
/*               GIMHC370 dependencies.                                 */
/*                                                                      */
/* ==================================================================== */

#include "output.hpp"

#include <cstdio>
#include <iomanip>
#include <sstream>

namespace {
    /* Escape double quotes per RFC 4180 by doubling them. */
    std::string csv_escape(const std::string &s) {
        std::string out;
        out.reserve(s.size() + 4);
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '"') {
                out += "\"\"";
            } else {
                out += s[i];
            }
        }
        return out;
    }

    /* escape quotes, backslashes, newlines, tabs and control characters */
    std::string json_escape(const std::string &s) {
        std::string out;
        out.reserve(s.size() + 8);
        for (size_t i = 0; i < s.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            if (c == '"') {
                out += "\\\"";
            } else if (c == '\\') {
                out += "\\\\";
            } else if (c == '\n') {
                out += "\\n";
            } else if (c == '\r') {
                out += "\\r";
            } else if (c == '\t') {
                out += "\\t";
            } else if (c < 32) {
                std::ostringstream oss;
                oss << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                    << static_cast<int>(c);
                out += oss.str();
            } else {
                out += static_cast<char>(c);
            }
        }
        return out;
    }

    /* joins a vector of strings iwth a separator, optinally truncating after max_items with "..." */
    std::string join_items(const std::vector<std::string> &items,
                           const std::string &sep,
                           size_t max_items = 0) {
        std::string out;
        size_t limit = (max_items > 0 && max_items < items.size()) ? max_items : items.size();
        for (size_t i = 0; i < limit; ++i) {
            if (i > 0) out += sep;
            out += items[i];
        }
        if (max_items > 0 && items.size() > max_items) {
            out += " ...";
        }
        return out;
    }

    /* Returns the first string value for a given subentry key on a CSIentry, on empty string if missing */
    std::string first_val(const CsiEntry &entry, const std::string &key) {
        const std::vector<std::string> *v = entry.find_subentry(key);
        if (v && !v->empty()) {
            return (*v)[0];
        }
        return std::string();
    }

    /* appends a key=value pair (comma-separated) to dest when val is non-empty */
    void append_kv(std::string &dest, const std::string &label, const std::string &val) {
        if (val.empty()) return;
        if (!dest.empty()) dest += ", ";
        dest += label;
        dest += "=";
        dest += val;
    }

    /* Build a compact summary string for table/CSV DETAILS column. */
    std::string build_human_details(const CsiEntry &entry) {
        std::string out;

        append_kv(out, "TYPE", first_val(entry, "SMODTYPE"));
        append_kv(out, "STATUS", first_val(entry, "STATUS"));

        /* Target/DLIB SYSMODs often report APPLY/ACCEPT/RESTORE/ERROR flags instead of STATUS. */
        if (first_val(entry, "STATUS").empty()) {
            std::string flags;
            if (first_val(entry, "APPLY") == "YES") flags += "APP";
            if (first_val(entry, "ACCEPT") == "YES") {
                if (!flags.empty()) flags += ",";
                flags += "ACC";
            }
            if (first_val(entry, "RESTORE") == "YES") {
                if (!flags.empty()) flags += ",";
                flags += "RES";
            }
            if (first_val(entry, "ERROR") == "YES") {
                if (!flags.empty()) flags += ",";
                flags += "ERR";
            }
            append_kv(out, "STATUS", flags);
        }

        std::string idate = first_val(entry, "INSTALLDATE");
        if (!idate.empty()) {
            append_kv(out, "DATE", idate);
        } else {
            append_kv(out, "RECDATE", first_val(entry, "RECDATE"));
        }

        const std::vector<std::string> *sids = entry.find_subentry("SOURCEID");
        if (sids && !sids->empty()) {
            append_kv(out, "SOURCEID", join_items(*sids, " ", 3));
        }

        /* Common fields for elements, DDDEFs, and HOLDDATA entries. */
        append_kv(out, "RMID", first_val(entry, "RMID"));
        append_kv(out, "DISTLIB", first_val(entry, "DISTLIB"));
        append_kv(out, "SYSLIB", first_val(entry, "SYSLIB"));
        append_kv(out, "DATASET", first_val(entry, "DATASET"));
        append_kv(out, "PATH", first_val(entry, "PATH"));
        append_kv(out, "VOLUME", first_val(entry, "VOLUME"));
        append_kv(out, "HOLDTYPE", first_val(entry, "HOLDTYPE"));
        append_kv(out, "REASON", first_val(entry, "REASON"));
        append_kv(out, "DESCRIPTION", first_val(entry, "DESCRIPTION"));

        /* Fallback for less common entry types so DETAILS is never blank when data exists. */
        if (out.empty()) {
            for (size_t i = 0; i < entry.subentries.size(); ++i) {
                const std::string &k = entry.subentries[i].first;
                const std::vector<std::string> &v = entry.subentries[i].second;
                if (k != "FMID" && !v.empty()) {
                    append_kv(out, k, join_items(v, " ", 3));
                    if (out.size() > 60) break;
                }
            }
        }

        return out;
    }

    /* Prints subentry key-value pairs as JSON arrays, keeping 0-1 item arrays on one line and wrapping larger item arrays */
    void print_subentry_list_json(const std::vector<SubentryPair> &subs,
                                  const std::string &indent) {
        for (size_t i = 0; i < subs.size(); ++i) {
            std::printf("%s\"%s\": ", indent.c_str(), json_escape(subs[i].first).c_str());
            const std::vector<std::string> &vals = subs[i].second;
            /* Always emit an array so scripts see a uniform type; wrap multi-item lists for readability. */
            if (vals.empty()) {
                std::printf("[]");
            } else if (vals.size() == 1) {
                std::printf("[\"%s\"]", json_escape(vals[0]).c_str());
            } else {
                std::printf("[\n");
                for (size_t j = 0; j < vals.size(); ++j) {
                    std::printf("%s  \"%s\"%s\n",
                                indent.c_str(),
                                json_escape(vals[j]).c_str(),
                                (j + 1 < vals.size()) ? "," : "");
                }
                std::printf("%s]", indent.c_str());
            }
            if (i + 1 < subs.size()) std::printf(",");
            std::printf("\n");
        }
    }
}

/*---------------------------------------------------------*/
/* ----------------------- Zones ------------------------- */
/*---------------------------------------------------------*/

/* FOrmats and prints calatloged zone records as a pipe-delimted table, CSV or JSON */
void print_zones(const std::vector<ZoneRecord> &zones, OutputFormat fmt) {
    if (fmt == FORMAT_CSV) {
        std::printf("ZONE,TYPE,CSI_DATASET\n");
        for (size_t i = 0; i < zones.size(); ++i) {
            std::printf("\"%s\",\"%s\",\"%s\"\n",
                        csv_escape(zones[i].name).c_str(),
                        csv_escape(zones[i].type).c_str(),
                        csv_escape(zones[i].csi).c_str());
        }
    } else if (fmt == FORMAT_JSON) {
        std::printf("[\n");
        for (size_t i = 0; i < zones.size(); ++i) {
            std::printf("  {\n");
            std::printf("    \"name\": \"%s\",\n", json_escape(zones[i].name).c_str());
            std::printf("    \"type\": \"%s\",\n", json_escape(zones[i].type).c_str());
            std::printf("    \"csi\": \"%s\"\n", json_escape(zones[i].csi).c_str());
            std::printf("  }%s\n", (i + 1 < zones.size()) ? "," : "");
        }
        std::printf("]\n");
    } else {
        std::printf("%-8s | %-7s | %s\n", "ZONE", "TYPE", "CSI DATA SET");
        std::printf("---------+---------+----------------------------------------------\n");
        for (size_t i = 0; i < zones.size(); ++i) {
            std::printf("%-8s | %-7s | %s\n",
                        zones[i].name.c_str(),
                        zones[i].type.c_str(),
                        zones[i].csi.c_str());
        }
    }
}

/*---------------------------------------------------------*/
/* -------------------- Entry Types ---------------------- */
/*---------------------------------------------------------*/

/* Formats and prints a zon'es type count summary */
void print_types(const std::string &zone,
                 const std::vector<TypeCount> &types,
                 OutputFormat fmt) {
    if (fmt == FORMAT_CSV) {
        std::printf("ZONE,TYPE,COUNT\n");
        for (size_t i = 0; i < types.size(); ++i) {
            std::printf("\"%s\",\"%s\",%d\n",
                        csv_escape(zone).c_str(),
                        csv_escape(types[i].type).c_str(),
                        types[i].count);
        }
    } else if (fmt == FORMAT_JSON) {
        std::printf("[\n");
        for (size_t i = 0; i < types.size(); ++i) {
            std::printf("  {\n");
            std::printf("    \"zone\": \"%s\",\n", json_escape(zone).c_str());
            std::printf("    \"type\": \"%s\",\n", json_escape(types[i].type).c_str());
            std::printf("    \"count\": %d\n", types[i].count);
            std::printf("  }%s\n", (i + 1 < types.size()) ? "," : "");
        }
        std::printf("]\n");
    } else {
        std::printf("%-8s | %-12s | %s\n", "ZONE", "TYPE", "ENTRIES");
        std::printf("---------+--------------+--------\n");
        for (size_t i = 0; i < types.size(); ++i) {
            std::printf("%-8s | %-12s | %d\n",
                        zone.c_str(),
                        types[i].type.c_str(),
                        types[i].count);
        }
    }
}

/*---------------------------------------------------------*/
/* --------------------- SOURCEIDs ----------------------- */
/*---------------------------------------------------------*/

/* Formats and prints a zone's SOURCEID list */
void print_sourceids(const std::string &zone,
                     const std::vector<std::string> &sourceids,
                     OutputFormat fmt) {
    if (fmt == FORMAT_CSV) {
        std::printf("ZONE,SOURCEID\n");
        for (size_t i = 0; i < sourceids.size(); ++i) {
            std::printf("\"%s\",\"%s\"\n",
                        csv_escape(zone).c_str(),
                        csv_escape(sourceids[i]).c_str());
        }
    } else if (fmt == FORMAT_JSON) {
        std::printf("[\n");
        for (size_t i = 0; i < sourceids.size(); ++i) {
            std::printf("  {\n");
            std::printf("    \"zone\": \"%s\",\n", json_escape(zone).c_str());
            std::printf("    \"sourceid\": \"%s\"\n", json_escape(sourceids[i]).c_str());
            std::printf("  }%s\n", (i + 1 < sourceids.size()) ? "," : "");
        }
        std::printf("]\n");
    } else {
        std::printf("%-8s | %s\n", "ZONE", "SOURCEID");
        std::printf("---------+--------------------\n");
        for (size_t i = 0; i < sourceids.size(); ++i) {
            std::printf("%-8s | %s\n", zone.c_str(), sourceids[i].c_str());
        }
    }
}

/*---------------------------------------------------------*/
/* -------------------- CSI Entries ---------------------- */
/*---------------------------------------------------------*/

/* Formats and prints entry results across all supported layouts */
void print_entries(const std::vector<CsiEntry> &entries,
                   OutputFormat fmt,
                   const std::string &zone_type) {
    if (fmt == FORMAT_PIPE) {
        if (entries.empty()) return;
        std::printf("%-8s | %-8s | %-8s | %s\n",
                    "ZONE", "TYPE", "ENTRY", "FMID");
        std::printf("---------+----------+----------+--------\n");
        for (size_t i = 0; i < entries.size(); ++i) {
            std::string fmid = entries[i].find_fmid();
            std::printf("%-8s | %-8s | %-8s | %s\n",
                        entries[i].zone.c_str(),
                        entries[i].etype.c_str(),
                        entries[i].name.c_str(),
                        fmid.c_str());
        }
    } else if (fmt == FORMAT_LIST) {
        if (entries.empty()) return;
        std::printf("%-8s | %-8s | %-8s\n", "ZONE", "TYPE", "ENTRY");
        std::printf("---------+----------+---------\n");
        for (size_t i = 0; i < entries.size(); ++i) {
            std::printf("%-8s | %-8s | %-8s\n",
                        entries[i].zone.c_str(),
                        entries[i].etype.c_str(),
                        entries[i].name.c_str());
        }
    } else if (fmt == FORMAT_CSV) {
        std::printf("ZONE,TYPE,ENTRY,FMID,DETAILS\n");
        for (size_t i = 0; i < entries.size(); ++i) {
            std::string fmid = entries[i].find_fmid();
            std::string details = build_human_details(entries[i]);
            std::printf("\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"\n",
                        csv_escape(entries[i].zone).c_str(),
                        csv_escape(entries[i].etype).c_str(),
                        csv_escape(entries[i].name).c_str(),
                        csv_escape(fmid).c_str(),
                        csv_escape(details).c_str());
        }
    } else if (fmt == FORMAT_JSON) {
        std::printf("[\n");
        for (size_t i = 0; i < entries.size(); ++i) {
            const CsiEntry &e = entries[i];
            std::string fmid = e.find_fmid();
            std::printf("  {\n");
            std::printf("    \"zone\": \"%s\",\n", json_escape(e.zone).c_str());
            std::printf("    \"type\": \"%s\",\n", json_escape(e.etype).c_str());
            std::printf("    \"entry\": \"%s\",\n", json_escape(e.name).c_str());
            std::printf("    \"fmid\": \"%s\",\n", json_escape(fmid).c_str());
            std::printf("    \"subentries\": {\n");
            print_subentry_list_json(e.subentries, "      ");
            std::printf("    }");
            if (!e.ver_blocks.empty()) {
                std::printf(",\n    \"ver\": [\n");
                for (size_t v = 0; v < e.ver_blocks.size(); ++v) {
                    std::printf("      {\n");
                    std::printf("        \"vernum\": \"%s\",\n",
                                json_escape(e.ver_blocks[v].vernum).c_str());
                    std::printf("        \"subentries\": {\n");
                    print_subentry_list_json(e.ver_blocks[v].subentries, "          ");
                    std::printf("        }\n");
                    std::printf("      }%s\n", (v + 1 < e.ver_blocks.size()) ? "," : "");
                }
                std::printf("    ]\n");
            } else {
                std::printf("\n");
            }
            std::printf("  }%s\n", (i + 1 < entries.size()) ? "," : "");
        }
        std::printf("]\n");
    } else if (fmt == FORMAT_DETAIL) {
        for (size_t i = 0; i < entries.size(); ++i) {
            const CsiEntry &e = entries[i];
            std::string zlabel = e.zone;
            if (!zone_type.empty()) {
                zlabel += " (" + zone_type + ")";
            }
            std::printf("Entry Type:  %-24s Zone Name: %s\n",
                        e.etype.c_str(), zlabel.c_str());
            if (!e.name.empty()) {
                std::printf("Entry Name:  %s\n", e.name.c_str());
            }
            std::printf("--------------------------------------------------------------------------------\n");
            for (size_t s = 0; s < e.subentries.size(); ++s) {
                const std::string &k = e.subentries[s].first;
                const std::vector<std::string> &vals = e.subentries[s].second;
                if (vals.empty()) {
                    std::printf("%-12s:\n", k.c_str());
                } else {
                    std::printf("%-12s: %s\n", k.c_str(), vals[0].c_str());
                    for (size_t vi = 1; vi < vals.size(); ++vi) {
                        std::printf("%-12s  %s\n", "", vals[vi].c_str());
                    }
                }
            }
            for (size_t v = 0; v < e.ver_blocks.size(); ++v) {
                const VerBlock &vb = e.ver_blocks[v];
                for (size_t vs = 0; vs < vb.subentries.size(); ++vs) {
                    std::string k = vb.subentries[vs].first + " VER(" + vb.vernum + ")";
                    const std::vector<std::string> &vals = vb.subentries[vs].second;
                    if (vals.empty()) {
                        std::printf("%-12s:\n", k.c_str());
                    } else {
                        std::printf("%-12s: %s\n", k.c_str(), vals[0].c_str());
                        for (size_t vi = 1; vi < vals.size(); ++vi) {
                            std::printf("%-12s  %s\n", "", vals[vi].c_str());
                        }
                    }
                }
            }
            std::printf("--------------------------------------------------------------------------------\n");
        }
    }
}
