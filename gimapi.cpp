/* ==================================================================== */
/*                                                                      */
/*  Module Name: gimapi.cpp                                             */
/*  Description: GIMAPI engine implementation. Handles dynamic fetch,   */
/*               OS-linkage calls, FREE cleanup, and conversion of      */
/*               GIMHC370 linked lists into C++ value types.            */
/*                                                                      */
/* ==================================================================== */

#ifndef _ALL_SOURCE
#define _ALL_SOURCE
#endif

#include "gimapi.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <sstream>
#include <stdio.h>
#include <sys/select.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

/*
 * z/OS xlC does not support the C-only _Packed keyword in C++ mode.
 * Wrapping <gimhc370.h> with #pragma pack(packed) and an empty _Packed
 * macro preserves the exact 1-byte struct alignment GIMAPI expects.
 */
extern "C" {
#pragma pack(packed)
#define _Packed
#include <gimhc370.h>
#undef _Packed
#pragma pack(reset)

/* release() requires an extern "C" function pointer in xlC. */
typedef void cfunc();
}

/* GIMAPI uses standard OS (MVS) linkage rather than C/LE linkage. */
extern "OS" {
typedef void APIPGM(char *cmd, void *parms, void **output, char *lang,
                    long *rc, long *cc, ITEM_LIST **msgbuff);
}

namespace {
    /* Fixed-width field lengths defined by IBM GIMHC370 control blocks. */
    const int kLenEtype  = 12;
    const int kLenEname  = 8;
    const int kLenZname  = 7;
    const int kLenVernum = 3;
    const int kLenTxtver = 3;
    const int kLenMsg    = 256;

    /* GIMAPI commands must be blank-padded to 8 characters. */
    char kCmdFree[]    = "FREE    ";
    char kCmdQuery[]   = "QUERY   ";
    char kCmdVersion[] = "VERSION ";
    char kLang[]       = "ENU";

    /* print GIMAPI return codes to stderr */
    void print_gimapi_messages(const char *prefix, long rc, long cc, ITEM_LIST *msgs) {
        std::fprintf(stderr, "%s RC=%ld CC=%ld\n", prefix, rc, cc);
        for (ITEM_LIST *cur = msgs; cur != nullptr; cur = cur->next) {
            long len = cur->datalen < kLenMsg ? cur->datalen : kLenMsg;
            if (len > 0 && cur->data != nullptr) {
                std::fprintf(stderr, "  %.*s\n", static_cast<int>(len), cur->data);
            }
        }
    }

    /* Parse a ZONEINDEX item formatted as "<zone>,<csi_dsn>,<type>" (with optional parens). */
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

                if (!rec.name.empty() && rec.name[0] == '(') {
                    rec.name.erase(0, 1);
                }
                if (!rec.type.empty() && rec.type[rec.type.size() - 1] == ')') {
                    rec.type.erase(rec.type.size() - 1);
                }
                return !rec.name.empty() && !rec.type.empty();
            }
        }

        /* Fallback for whitespace/paren-delimited ZONEINDEX formatting. */
        for (size_t i = 0; i < buf.size(); ++i) {
            if (buf[i] == ',' || buf[i] == '(' || buf[i] == ')') buf[i] = ' ';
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

    /* parse GIMAPI ITEM_LIST linked list into a vector string */
    std::vector<std::string> extract_item_list(ITEM_LIST *head) {
        std::vector<std::string> vals;
        for (ITEM_LIST *it = head; it != nullptr; it = it->next) {
            if (it->data != nullptr && it->datalen > 0) {
                vals.push_back(trim_copy(it->data, static_cast<size_t>(it->datalen)));
            }
        }
        return vals;
    }

    /* Deep-copy a GIMAPI CSI_ENTRY tree into a self-contained CsiEntry value. */
    CsiEntry convert_csi_entry(CSI_ENTRY *curentry, const std::string &etype) {
        CsiEntry entry;
        entry.etype = etype;
        entry.zone  = to_upper(trim_copy(curentry->zonename, kLenZname));
        entry.name  = trim_copy(curentry->entryname, kLenEname);

        for (SUBENTRY *cursub = curentry->subentries; cursub != nullptr; cursub = cursub->next) {
            std::string subtype = trim_copy(cursub->type, kLenEtype);
            if (subtype.compare(0, kLenTxtver, "VER") == 0) {
                /* VER subentries point to a linked list of P_VER blocks rather than ITEM_LIST. */
                for (P_VER curver = static_cast<P_VER>(cursub->subentrydata);
                     curver != nullptr; curver = curver->next) {
                    VerBlock vb;
                    vb.vernum = trim_copy(curver->vernum, kLenVernum);
                    for (SUBENTRY *vs = curver->verdata; vs != nullptr; vs = vs->next) {
                        std::string vtype = trim_copy(vs->type, kLenEtype);
                        vb.subentries.push_back(std::make_pair(
                            vtype, extract_item_list(static_cast<ITEM_LIST *>(vs->subentrydata))));
                    }
                    entry.ver_blocks.push_back(vb);
                }
            } else {
                entry.subentries.push_back(std::make_pair(
                    subtype, extract_item_list(static_cast<ITEM_LIST *>(cursub->subentrydata))));
            }
        }
        return entry;
    }

    /* Return true if etype is a zone-definition control entry hidden in target/DLIB zones. */
    bool is_zone_control_entry(const std::string &etype) {
        return etype == "TARGETZONE" || etype == "DLIBZONE" ||
               etype == "GLOBALZONE" || etype == "ZONESET";
    }

    /* order typecount records alphabetically by entry type */
    bool compare_type_count(const TypeCount &a, const TypeCount &b) {
        return a.type < b.type;
    }

    /*
     * RAII terminal spinner that animates on stderr while a blocking GIMAPI
     * call executes. Uses a forked child polling a pipe via select() so the
     * animation updates smoothly without sharing LE/GIMAPI address space.
     */
    class ProgressSpinner {
    public:
        ProgressSpinner(bool enabled, const std::string &label = std::string())
            : pipe_wr_(-1), pid_(-1) {
            if (!enabled || isatty(fileno(stderr)) == 0) return;

            int fds[2];
            if (pipe(fds) != 0) return;

            pid_t pid = fork();
            if (pid < 0) {
                close(fds[0]);
                close(fds[1]);
                return;
            }
            if (pid == 0) {
                close(fds[1]);
                static const char kFrames[] = "|/-\\";
                size_t idx = 0;
                for (;;) {
                    if (label.empty()) {
                        std::fprintf(stderr, "\r%c ", kFrames[idx % 4]);
                    } else {
                        std::fprintf(stderr, "\r%c %s", kFrames[idx % 4], label.c_str());
                    }
                    std::fflush(stderr);
                    ++idx;

                    fd_set rfds;
                    FD_ZERO(&rfds);
                    FD_SET(fds[0], &rfds);
                    struct timeval tv;
                    tv.tv_sec = 0;
                    tv.tv_usec = 100000; /* 100 ms */
                    int sel = select(fds[0] + 1, &rfds, nullptr, nullptr, &tv);
                    if (sel != 0) {
                        break;
                    }
                }
                close(fds[0]);
                size_t clear_len = 2 + label.size();
                std::string spaces(clear_len, ' ');
                std::fprintf(stderr, "\r%s\r", spaces.c_str());
                std::fflush(stderr);
                _exit(0);
            }

            close(fds[0]);
            pipe_wr_ = fds[1];
            pid_ = pid;
        }

        ~ProgressSpinner() {
            stop();
        }

        void stop() {
            if (pipe_wr_ >= 0) {
                close(pipe_wr_);
                pipe_wr_ = -1;
            }
            if (pid_ > 0) {
                int status = 0;
                waitpid(pid_, &status, 0);
                pid_ = -1;
            }
        }

    private:
        ProgressSpinner(const ProgressSpinner &);
        ProgressSpinner &operator=(const ProgressSpinner &);

        int pipe_wr_;
        pid_t pid_;
    };
}

/*---------------------------------------------------------*/
/* ------------------ STRING FUNCTIONS --------------------*/
/*---------------------------------------------------------*/

/* uppercase strings */
std::string to_upper(std::string s) {
    for (size_t i = 0; i < s.size(); ++i) {
        s[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[i])));
    }
    return s;
}

/* strip leading and trailing whitespace */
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

/*---------------------------------------------------------*/
/* ---------------- CSI Entry FUNCTIONS -------------------*/
/*---------------------------------------------------------*/

/* lookup subentry by key name. returns list of value, or null pointer */
const std::vector<std::string> *CsiEntry::find_subentry(const std::string &key) const {
    for (size_t i = 0; i < subentries.size(); ++i) {
        if (subentries[i].first == key) return &subentries[i].second;
    }
    return nullptr;
}

/* Extract FMID from VER blocks. Else, searches top-level FMID or HOLDFMID subentries */
std::string CsiEntry::find_fmid() const {
    /* Prefer FMID inside VER(nnn) blocks (standard for SYSMOD entries). */
    for (size_t i = 0; i < ver_blocks.size(); ++i) {
        const std::vector<SubentryPair> &vsubs = ver_blocks[i].subentries;
        for (size_t j = 0; j < vsubs.size(); ++j) {
            if (vsubs[j].first == "FMID" && !vsubs[j].second.empty()) {
                return vsubs[j].second[0];
            }
        }
    }
    /* Fall back to top-level FMID (elements) or HOLDFMID (HOLDDATA). */
    const std::vector<std::string> *fmid = find_subentry("FMID");
    if (fmid != nullptr && !fmid->empty()) return (*fmid)[0];

    const std::vector<std::string> *hfmid = find_subentry("HOLDFMID");
    if (hfmid != nullptr && !hfmid->empty()) return (*hfmid)[0];

    return std::string();
}

/*---------------------------------------------------------*/
/* ------------------- GIMAPI Session ---------------------*/
/*---------------------------------------------------------*/

struct GimapiSession::Impl {
    APIPGM *fn;

    Impl() : fn(nullptr) {}

    /* Release GIMAPI-allocated result chains and message buffers after each call. */
    void free_results(ITEM_LIST *&msgbuff) {
        long rc = 0, cc = 0;
        fn(kCmdFree, nullptr, nullptr, kLang, &rc, &cc, &msgbuff);
        msgbuff = nullptr;
    }
};

/* Dynamically loads GIMAPI modul, initialize impl pointer */
GimapiSession::GimapiSession() : impl_(new Impl()) {
    impl_->fn = reinterpret_cast<APIPGM *>(fetch("GIMAPI  "));
    if (!impl_->fn) {
        delete impl_;
        impl_ = nullptr;
    }
}

/* Releases GIMAPI module, clean up impl pointer */
GimapiSession::~GimapiSession() {
    if (impl_) {
        if (impl_->fn) {
            release(reinterpret_cast<cfunc *>(impl_->fn));
        }
        delete impl_;
        impl_ = nullptr;
    }
}

/* Call GIMAPI to get the GIMAPI verion */
std::string GimapiSession::version() {
    if (!impl_) return std::string();

    API_VERSION *ver = nullptr;
    ITEM_LIST *msgbuff = nullptr;
    long rc = 0, cc = 0;

    impl_->fn(kCmdVersion, nullptr, reinterpret_cast<void **>(&ver), kLang, &rc, &cc, &msgbuff);
    std::string out;
    if (rc == 0 && ver != nullptr) {
        out = std::string(ver->apiver, 2) + "." +
              std::string(ver->apirel, 2) + "." +
              std::string(ver->apimod, 2) +
              " (PTF: " + std::string(ver->apiptf, 2) +
              ", EPTF: " + std::string(ver->apieptf, 3) + ")";
    }
    impl_->free_results(msgbuff);
    return out;
}

/* Queries GLOBALZONE and ZONEINDEX in GLOBAL for all catalogued entries for target/DLIB zones */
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
                            records.push_back(rec);
                        }
                    }
                }
            }
        }
    }

    impl_->free_results(msgbuff);
    return records;
}

/* Executes GIMAPI query against a single zone */
int GimapiSession::query_zone(const std::string &csi,
                              const std::string &zone,
                              const std::string &ent,
                              const std::string &subent,
                              const std::string &filter,
                              std::vector<CsiEntry> &out,
                              bool show_progress,
                              bool include_subentries,
                              const std::string &progress_label) {
    if (!impl_) return 16;

    bool is_wildcard = (ent.empty() || ent == "*");
    bool is_global   = (zone == "GLOBAL");
    std::string star = "*";
    std::string blank;

    QUERY_PARMS qp;
    P_QUERY_PARMS pqp = &qp;
    qp.csi          = const_cast<char *>(csi.c_str());
    qp.csilen       = static_cast<long>(csi.size());
    qp.zone         = const_cast<char *>(zone.c_str());
    qp.zonelen      = static_cast<long>(zone.size());
    qp.entrytype    = is_wildcard ? const_cast<char *>(star.c_str())
                                  : const_cast<char *>(ent.c_str());
    qp.entrylen     = is_wildcard ? 1 : static_cast<long>(ent.size());
    if (!include_subentries) {
        qp.subentrytype = const_cast<char *>(blank.c_str());
        qp.subentrylen  = 0;
    } else if (subent.empty()) {
        qp.subentrytype = const_cast<char *>(star.c_str());
        qp.subentrylen  = 1;
    } else {
        qp.subentrytype = const_cast<char *>(subent.c_str());
        qp.subentrylen  = static_cast<long>(subent.size());
    }
    qp.filter       = const_cast<char *>(filter.c_str());
    qp.filterlen    = static_cast<long>(filter.size());

    ENTRY_LIST *qreslt = nullptr;
    ITEM_LIST *msgbuff = nullptr;
    long rc = 0, cc = 0;

    {
        ProgressSpinner spinner(show_progress, progress_label);
        impl_->fn(kCmdQuery, &pqp, reinterpret_cast<void **>(&qreslt), kLang, &rc, &cc, &msgbuff);

        /* Fall back to blank entrytype if wildcard '*' is rejected (unless no-match RC=4 CC=32000). */
        if (rc != 0 && !(rc == 4 && cc == 32000) && is_wildcard) {
            if (msgbuff != nullptr) impl_->free_results(msgbuff);
            rc = 0; cc = 0; qreslt = nullptr;
            qp.entrytype = const_cast<char *>(blank.c_str());
            qp.entrylen  = 0;
            impl_->fn(kCmdQuery, &pqp, reinterpret_cast<void **>(&qreslt), kLang, &rc, &cc, &msgbuff);
        }

        /* Some entry types/releases reject subentry="*"; retry with empty subentrytype. */
        if (rc != 0 && !(rc == 4 && cc == 32000) && include_subentries && subent.empty()) {
            if (msgbuff != nullptr) impl_->free_results(msgbuff);
            rc = 0; cc = 0; qreslt = nullptr;
            qp.subentrytype = const_cast<char *>(blank.c_str());
            qp.subentrylen  = 0;
            impl_->fn(kCmdQuery, &pqp, reinterpret_cast<void **>(&qreslt), kLang, &rc, &cc, &msgbuff);
        }
    }

    if (rc == 0 && qreslt != nullptr) {
        for (ENTRY_LIST *ce = qreslt; ce != nullptr; ce = ce->next) {
            std::string etype = trim_copy(ce->type, kLenEtype);
            if (is_wildcard && !is_global && is_zone_control_entry(etype)) {
                continue;
            }
            for (CSI_ENTRY *centry = ce->entries; centry != nullptr; centry = centry->next) {
                out.push_back(convert_csi_entry(centry, etype));
            }
        }
        impl_->free_results(msgbuff);
        return 0;
    }

    /* RC=4 CC=32000 indicates no entries matched the query in this zone. */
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

/* Queries all entry ttypes in a zone, filters out zone-definition control entries for trarge/DLIB zones. Returns sorted type count totals */
std::vector<TypeCount> GimapiSession::list_types(const std::string &csi,
                                                 const std::string &zone,
                                                 bool show_progress,
                                                 const std::string &progress_label) {
    std::vector<TypeCount> types;
    if (!impl_) return types;

    bool is_global = (zone == "GLOBAL");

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

    {
        ProgressSpinner spinner(show_progress, progress_label);
        impl_->fn(kCmdQuery, &pqp, reinterpret_cast<void **>(&qreslt), kLang, &rc, &cc, &msgbuff);
    }

    /* Fall back to blank entrytype if wildcard '*' is rejected. */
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
            /* Hide zone-definition control entries when listing a target/DLIB zone. */
            if (!is_global && is_zone_control_entry(tname)) {
                continue;
            }
            int n_entries = 0;
            for (CSI_ENTRY *centry = ce->entries; centry != nullptr; centry = centry->next) {
                ++n_entries;
            }
            types.push_back(TypeCount(tname, n_entries));
        }
    }

    if (qreslt != nullptr || msgbuff != nullptr) {
        impl_->free_results(msgbuff);
    }

    std::sort(types.begin(), types.end(), compare_type_count);
    return types;
}

/* Queries SYSMOD SOURCEID subentries in a zone, returns sorted list with no duplicates */
std::vector<std::string> GimapiSession::list_sourceids(const std::string &csi,
                                                       const std::string &zone,
                                                       bool show_progress,
                                                       const std::string &progress_label) {
    std::vector<std::string> result;
    if (!impl_) return result;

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

    {
        ProgressSpinner spinner(show_progress, progress_label);
        impl_->fn(kCmdQuery, &pqp, reinterpret_cast<void **>(&qreslt), kLang, &rc, &cc, &msgbuff);
    }

    if (rc != 0 && rc > 4) {
        print_gimapi_messages("Error querying SOURCEIDs:", rc, cc, msgbuff);
        if (msgbuff != nullptr) impl_->free_results(msgbuff);
        return result;
    }

    /* std::set deduplicates and sorts SOURCEIDs alphabetically in one pass. */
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
