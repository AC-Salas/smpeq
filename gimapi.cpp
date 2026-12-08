/* ==================================================================== */
/*                                                                      */
/*  Module Name: gimapi.cpp                                             */
/*  Description: GIMAPI engine implementation. Handles dynamic fetch,   */
/*               OS-linkage calls, FREE cleanup, and conversion of      */
/*               GIMHC370 linked lists into C++ value types.            */
/*                                                                      */
/* ==================================================================== */

#include "gimapi.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <sstream>
#include <unistd.h>

extern "C" {
#pragma pack(packed)
#define _Packed
#include <gimhc370.h>
#undef _Packed
#pragma pack(reset)

typedef void cfunc();
}

extern "OS" {
typedef void APIPGM(char *cmd, void *parms, void **output, char *lang,
                    long *rc, long *cc, ITEM_LIST **msgbuff);
}

namespace {

const int kLenEtype  = 12;
const int kLenEname  = 8;
const int kLenZname  = 7;
const int kLenVernum = 3;
const int kLenTxtver = 3;
const int kLenMsg    = 256;

char kCmdFree[]    = "FREE    ";
char kCmdQuery[]   = "QUERY   ";
char kCmdVersion[] = "VERSION ";
char kLang[]       = "ENU";

void print_gimapi_messages(const char *prefix, long rc, long cc, ITEM_LIST *msgs) {
    std::fprintf(stderr, "%s RC=%ld CC=%ld\n", prefix, rc, cc);
    for (ITEM_LIST *cur = msgs; cur != nullptr; cur = cur->next) {
        long len = cur->datalen < kLenMsg ? cur->datalen : kLenMsg;
        if (len > 0 && cur->data != nullptr) {
            std::fprintf(stderr, "  %.*s\n", static_cast<int>(len), cur->data);
        }
    }
}

bool parse_zone_item(const char *raw, long datalen, ZoneRecord &rec) {
    if (raw == nullptr || datalen <= 0) return false;

    std::string buf(raw, static_cast<size_t>(datalen));
    size_t c1 = buf.find(',');
    if (c1 != std::string::npos) {
        size_t c2 = buf.find(',', c1 + 1);
        if (c2 != std::string::npos) {
            rec.name = to_upper(trim_copy(buf.substr(0, c1)));
            rec.csi  = to_upper(trim_copy(buf.substr(c1 + 1, c2 - c1 - 1)));
            rec.type = to_upper(trim_copy(buf.substr(c2 + 1)));

            if (!rec.name.empty() && rec.name.front() == '(') {
                rec.name.erase(0, 1);
            }
            if (!rec.type.empty() && rec.type.back() == ')') {
                rec.type.pop_back();
            }
            return !rec.name.empty() && !rec.type.empty();
        }
    }

    /* Fallback: whitespace/paren-separated tokens */
    for (char &ch : buf) {
        if (ch == ',' || ch == '(' || ch == ')') ch = ' ';
    }
    std::istringstream iss(buf);
    if (iss >> rec.name >> rec.csi >> rec.type) {
        rec.name = to_upper(rec.name);
        rec.csi  = to_upper(rec.csi);
        rec.type = to_upper(rec.type);
        return !rec.name.empty() && !rec.type.empty();
    }
    return false;
}

std::vector<std::string> extract_item_list(ITEM_LIST *head) {
    std::vector<std::string> vals;
    for (ITEM_LIST *it = head; it != nullptr; it = it->next) {
        if (it->data != nullptr && it->datalen > 0) {
            vals.push_back(trim_copy(it->data, static_cast<size_t>(it->datalen)));
        }
    }
    return vals;
}

CsiEntry convert_csi_entry(CSI_ENTRY *curentry, const std::string &etype) {
    CsiEntry entry;
    entry.etype = etype;
    entry.zone  = to_upper(trim_copy(curentry->zonename, kLenZname));
    entry.name  = trim_copy(curentry->entryname, kLenEname);

    for (SUBENTRY *cursub = curentry->subentries; cursub != nullptr; cursub = cursub->next) {
        std::string subtype = trim_copy(cursub->type, kLenEtype);
        if (subtype.compare(0, kLenTxtver, "VER") == 0) {
            for (P_VER curver = static_cast<P_VER>(cursub->subentrydata);
                 curver != nullptr; curver = curver->next) {
                VerBlock vb;
                vb.vernum = trim_copy(curver->vernum, kLenVernum);
                for (SUBENTRY *vs = curver->verdata; vs != nullptr; vs = vs->next) {
                    std::string vtype = trim_copy(vs->type, kLenEtype);
                    vb.subentries.push_back(std::make_pair(
                        vtype, extract_item_list(static_cast<ITEM_LIST *>(vs->subentrydata))));
                }
                entry.ver_blocks.push_back(std::move(vb));
            }
        } else {
            entry.subentries.push_back(std::make_pair(
                subtype, extract_item_list(static_cast<ITEM_LIST *>(cursub->subentrydata))));
        }
    }
    return entry;
}

void clear_tty_status() {
    std::fprintf(stderr, "\r                                                                \r");
    std::fflush(stderr);
}

} // namespace

/* ---------------- String Utilities ---------------- */

std::string to_upper(std::string s) {
    for (char &ch : s) {
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }
    return s;
}

std::string trim_copy(const char *src, size_t len) {
    if (src == nullptr || len == 0) return std::string();
    size_t start = 0;
    size_t end = len;
    while (start < end && (std::isspace(static_cast<unsigned char>(src[start])) || src[start] == '\0')) {
        ++start;
    }
    while (end > start && (std::isspace(static_cast<unsigned char>(src[end - 1])) || src[end - 1] == '\0')) {
        --end;
    }
    return std::string(src + start, end - start);
}

std::string trim_copy(const std::string &s) {
    return trim_copy(s.data(), s.size());
}

/* ---------------- CsiEntry Helpers ---------------- */

const std::vector<std::string> *CsiEntry::find_subentry(const std::string &key) const {
    for (const auto &kv : subentries) {
        if (kv.first == key) return &kv.second;
    }
    return nullptr;
}

std::string CsiEntry::find_fmid() const {
    for (const auto &vb : ver_blocks) {
        for (const auto &kv : vb.subentries) {
            if (kv.first == "FMID" && !kv.second.empty()) {
                return kv.second.front();
            }
        }
    }
    if (const auto *fmid = find_subentry("FMID")) {
        if (!fmid->empty()) return fmid->front();
    }
    if (const auto *hfmid = find_subentry("HOLDFMID")) {
        if (!hfmid->empty()) return hfmid->front();
    }
    return std::string();
}

/* ---------------- GimapiSession ---------------- */

struct GimapiSession::Impl {
    APIPGM *fn = nullptr;

    void free_results(ITEM_LIST *&msgbuff) {
        long rc = 0, cc = 0;
        fn(kCmdFree, nullptr, nullptr, kLang, &rc, &cc, &msgbuff);
        msgbuff = nullptr;
    }
};

GimapiSession::GimapiSession() : impl_(new Impl()) {
    impl_->fn = reinterpret_cast<APIPGM *>(fetch("GIMAPI  "));
    if (!impl_->fn) {
        delete impl_;
        impl_ = nullptr;
    }
}

GimapiSession::~GimapiSession() {
    if (impl_) {
        if (impl_->fn) {
            release(reinterpret_cast<cfunc *>(impl_->fn));
        }
        delete impl_;
        impl_ = nullptr;
    }
}

std::string GimapiSession::version() {
    if (!impl_) return std::string();

    API_VERSION *ver = nullptr;
    ITEM_LIST *msgbuff = nullptr;
    long rc = 0, cc = 0;

    impl_->fn(kCmdVersion, nullptr, reinterpret_cast<void **>(&ver), kLang, &rc, &cc, &msgbuff);
    std::string out;
    if (rc == 0 && ver != nullptr) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.2s.%.2s.%.2s (PTF: %.2s, EPTF: %.3s)",
                      ver->apiver, ver->apirel, ver->apimod,
                      ver->apiptf, ver->apieptf);
        out = buf;
    }
    impl_->free_results(msgbuff);
    return out;
}

std::vector<ZoneRecord> GimapiSession::fetch_zone_index(const std::string &csi) {
    std::vector<ZoneRecord> records;
    if (!impl_) return records;

    std::string zone = "GLOBAL";
    std::string ent  = "GLOBALZONE";
    std::string sub  = "ZONEINDEX";
    std::string flt;

    QUERY_PARMS qp;
    P_QUERY_PARMS pqp = &qp;
    qp.csi          = const_cast<char *>(csi.c_str());
    qp.csilen       = static_cast<long>(csi.size());
    qp.zone         = const_cast<char *>(zone.c_str());
    qp.zonelen      = static_cast<long>(zone.size());
    qp.entrytype    = const_cast<char *>(ent.c_str());
    qp.entrylen     = static_cast<long>(ent.size());
    qp.subentrytype = const_cast<char *>(sub.c_str());
    qp.subentrylen  = static_cast<long>(sub.size());
    qp.filter       = const_cast<char *>(flt.c_str());
    qp.filterlen    = 0;

    ENTRY_LIST *qreslt = nullptr;
    ITEM_LIST *msgbuff = nullptr;
    long rc = 0, cc = 0;

    impl_->fn(kCmdQuery, &pqp, reinterpret_cast<void **>(&qreslt), kLang, &rc, &cc, &msgbuff);
    if (rc != 0 && rc > 4) {
        print_gimapi_messages("Error querying ZONEINDEX:", rc, cc, msgbuff);
        impl_->free_results(msgbuff);
        return records;
    }

    for (ENTRY_LIST *ce = qreslt; ce != nullptr; ce = ce->next) {
        for (CSI_ENTRY *centry = ce->entries; centry != nullptr; centry = centry->next) {
            for (SUBENTRY *csub = centry->subentries; csub != nullptr; csub = csub->next) {
                std::string stype = trim_copy(csub->type, kLenEtype);
                if (stype.compare(0, 9, "ZONEINDEX") == 0) {
                    for (ITEM_LIST *it = static_cast<ITEM_LIST *>(csub->subentrydata);
                         it != nullptr; it = it->next) {
                        ZoneRecord rec;
                        if (parse_zone_item(it->data, it->datalen, rec)) {
                            records.push_back(std::move(rec));
                        }
                    }
                }
            }
        }
    }

    impl_->free_results(msgbuff);
    return records;
}

int GimapiSession::query_zone(const std::string &csi,
                              const std::string &zone,
                              const std::string &ent,
                              const std::string &subent,
                              const std::string &filter,
                              std::vector<CsiEntry> &out,
                              bool show_progress) {
    if (!impl_) return 16;

    bool is_tty = show_progress && (isatty(fileno(stderr)) != 0);
    if (is_tty) {
        if (!filter.empty()) {
            std::fprintf(stderr, "Querying %s in %s (filter: %s)...",
                         ent.c_str(), zone.c_str(), filter.c_str());
        } else {
            std::fprintf(stderr, "Querying %s in %s...", ent.c_str(), zone.c_str());
        }
        std::fflush(stderr);
    }

    std::string star = "*";
    std::string blank;

    QUERY_PARMS qp;
    P_QUERY_PARMS pqp = &qp;
    qp.csi          = const_cast<char *>(csi.c_str());
    qp.csilen       = static_cast<long>(csi.size());
    qp.zone         = const_cast<char *>(zone.c_str());
    qp.zonelen      = static_cast<long>(zone.size());
    qp.entrytype    = const_cast<char *>(ent.c_str());
    qp.entrylen     = static_cast<long>(ent.size());
    qp.subentrytype = subent.empty() ? const_cast<char *>(star.c_str())
                                     : const_cast<char *>(subent.c_str());
    qp.subentrylen  = subent.empty() ? 1 : static_cast<long>(subent.size());
    qp.filter       = const_cast<char *>(filter.c_str());
    qp.filterlen    = static_cast<long>(filter.size());

    ENTRY_LIST *qreslt = nullptr;
    ITEM_LIST *msgbuff = nullptr;
    long rc = 0, cc = 0;

    impl_->fn(kCmdQuery, &pqp, reinterpret_cast<void **>(&qreslt), kLang, &rc, &cc, &msgbuff);

    /* If '*' failed, retry with blank subentrytype (len 0) */
    if (rc != 0 && subent.empty()) {
        if (msgbuff != nullptr) impl_->free_results(msgbuff);
        rc = 0; cc = 0; qreslt = nullptr;
        qp.subentrytype = const_cast<char *>(blank.c_str());
        qp.subentrylen  = 0;
        impl_->fn(kCmdQuery, &pqp, reinterpret_cast<void **>(&qreslt), kLang, &rc, &cc, &msgbuff);
    }

    if (is_tty) clear_tty_status();

    if (rc == 0 && qreslt != nullptr) {
        for (ENTRY_LIST *ce = qreslt; ce != nullptr; ce = ce->next) {
            std::string etype = trim_copy(ce->type, kLenEtype);
            for (CSI_ENTRY *centry = ce->entries; centry != nullptr; centry = centry->next) {
                out.push_back(convert_csi_entry(centry, etype));
            }
        }
        impl_->free_results(msgbuff);
        return 0;
    }

    if (rc == 4 && cc == 32000) {
        if (msgbuff != nullptr) impl_->free_results(msgbuff);
        return 0;
    }

    if (rc != 0) {
        std::string prefix = "Note: Query in zone '" + zone + "' returned";
        print_gimapi_messages(prefix.c_str(), rc, cc, msgbuff);
        if (msgbuff != nullptr) impl_->free_results(msgbuff);
        return static_cast<int>(rc);
    }

    return 0;
}

std::vector<TypeCount> GimapiSession::list_types(const std::string &csi,
                                                 const std::string &zone,
                                                 bool show_progress) {
    std::vector<TypeCount> types;
    if (!impl_) return types;

    bool is_global = (zone == "GLOBAL");
    bool is_tty = show_progress && (isatty(fileno(stderr)) != 0);
    if (is_tty) {
        std::fprintf(stderr, "Discovering entry types in zone %s...", zone.c_str());
        std::fflush(stderr);
    }

    std::string star = "*";
    std::string blank;

    QUERY_PARMS qp;
    P_QUERY_PARMS pqp = &qp;
    qp.csi          = const_cast<char *>(csi.c_str());
    qp.csilen       = static_cast<long>(csi.size());
    qp.zone         = const_cast<char *>(zone.c_str());
    qp.zonelen      = static_cast<long>(zone.size());
    qp.entrytype    = const_cast<char *>(star.c_str());
    qp.entrylen     = 1;
    qp.subentrytype = const_cast<char *>(blank.c_str());
    qp.subentrylen  = 0;
    qp.filter       = const_cast<char *>(blank.c_str());
    qp.filterlen    = 0;

    ENTRY_LIST *qreslt = nullptr;
    ITEM_LIST *msgbuff = nullptr;
    long rc = 0, cc = 0;

    impl_->fn(kCmdQuery, &pqp, reinterpret_cast<void **>(&qreslt), kLang, &rc, &cc, &msgbuff);
    if (is_tty) clear_tty_status();

    if (rc != 0) {
        if (msgbuff != nullptr) impl_->free_results(msgbuff);
        rc = 0; cc = 0; qreslt = nullptr;
        qp.entrytype = const_cast<char *>(blank.c_str());
        qp.entrylen  = 0;
        impl_->fn(kCmdQuery, &pqp, reinterpret_cast<void **>(&qreslt), kLang, &rc, &cc, &msgbuff);
    }

    if (rc == 0 && qreslt != nullptr) {
        for (ENTRY_LIST *ce = qreslt; ce != nullptr; ce = ce->next) {
            std::string tname = trim_copy(ce->type, kLenEtype);
            if (tname.empty()) continue;
            if (!is_global &&
                (tname == "TARGETZONE" || tname == "DLIBZONE" ||
                 tname == "GLOBALZONE" || tname == "ZONESET")) {
                continue;
            }
            int n_entries = 0;
            for (CSI_ENTRY *centry = ce->entries; centry != nullptr; centry = centry->next) {
                ++n_entries;
            }
            types.push_back(TypeCount{tname, n_entries});
        }
    }

    if (qreslt != nullptr || msgbuff != nullptr) {
        impl_->free_results(msgbuff);
    }

    std::sort(types.begin(), types.end(),
              [](const TypeCount &a, const TypeCount &b) { return a.type < b.type; });
    return types;
}

std::vector<std::string> GimapiSession::list_sourceids(const std::string &csi,
                                                       const std::string &zone,
                                                       bool show_progress) {
    std::vector<std::string> result;
    if (!impl_) return result;

    bool is_tty = show_progress && (isatty(fileno(stderr)) != 0);
    if (is_tty) {
        std::fprintf(stderr, "Discovering SOURCEIDs in zone %s...", zone.c_str());
        std::fflush(stderr);
    }

    std::string ent = "SYSMOD";
    std::string sub = "SOURCEID";
    std::string blank;

    QUERY_PARMS qp;
    P_QUERY_PARMS pqp = &qp;
    qp.csi          = const_cast<char *>(csi.c_str());
    qp.csilen       = static_cast<long>(csi.size());
    qp.zone         = const_cast<char *>(zone.c_str());
    qp.zonelen      = static_cast<long>(zone.size());
    qp.entrytype    = const_cast<char *>(ent.c_str());
    qp.entrylen     = static_cast<long>(ent.size());
    qp.subentrytype = const_cast<char *>(sub.c_str());
    qp.subentrylen  = static_cast<long>(sub.size());
    qp.filter       = const_cast<char *>(blank.c_str());
    qp.filterlen    = 0;

    ENTRY_LIST *qreslt = nullptr;
    ITEM_LIST *msgbuff = nullptr;
    long rc = 0, cc = 0;

    impl_->fn(kCmdQuery, &pqp, reinterpret_cast<void **>(&qreslt), kLang, &rc, &cc, &msgbuff);
    if (is_tty) clear_tty_status();

    if (rc != 0 && rc > 4) {
        print_gimapi_messages("Error querying SOURCEIDs:", rc, cc, msgbuff);
        if (msgbuff != nullptr) impl_->free_results(msgbuff);
        return result;
    }

    std::set<std::string> unique_sids;
    for (ENTRY_LIST *ce = qreslt; ce != nullptr; ce = ce->next) {
        for (CSI_ENTRY *centry = ce->entries; centry != nullptr; centry = centry->next) {
            for (SUBENTRY *csub = centry->subentries; csub != nullptr; csub = csub->next) {
                std::string stype = trim_copy(csub->type, kLenEtype);
                if (stype == "SOURCEID") {
                    for (ITEM_LIST *it = static_cast<ITEM_LIST *>(csub->subentrydata);
                         it != nullptr; it = it->next) {
                        std::string sid = to_upper(trim_copy(it->data, static_cast<size_t>(it->datalen)));
                        if (!sid.empty()) unique_sids.insert(sid);
                    }
                }
            }
        }
    }

    if (qreslt != nullptr || msgbuff != nullptr) {
        impl_->free_results(msgbuff);
    }

    result.assign(unique_sids.begin(), unique_sids.end());
    return result;
}
