/* ==================================================================== */
/*                                                                      */
/*  Module Name: gimapi.hpp                                             */
/*  Description: RAII wrapper and pure C++ data models for IBM GIMAPI.  */
/*               Isolates all GIMHC370 / OS-linkage details inside      */
/*               gimapi.cpp.                                            */
/*                                                                      */
/* ==================================================================== */

#ifndef SMPEQ_GIMAPI_HPP
#define SMPEQ_GIMAPI_HPP

#include <string>
#include <utility>
#include <vector>

struct ZoneRecord {
    std::string name;
    std::string type;
    std::string csi;
};

struct TypeCount {
    std::string type;
    int count;
};

struct VerBlock {
    std::string vernum;
    std::vector<std::pair<std::string, std::vector<std::string>>> subentries;
};

struct CsiEntry {
    std::string zone;
    std::string etype;
    std::string name;
    std::vector<std::pair<std::string, std::vector<std::string>>> subentries;
    std::vector<VerBlock> ver_blocks;

    /* Return values for the first matching subentry key, or nullptr */
    const std::vector<std::string> *find_subentry(const std::string &key) const;

    /* Extract owning FMID from VER subentries, top-level FMID, or HOLDFMID */
    std::string find_fmid() const;
};

/* String utilities */
std::string to_upper(std::string s);
std::string trim_copy(const char *src, size_t len);
std::string trim_copy(const std::string &s);

/* RAII wrapper around the dynamically fetched GIMAPI service routine */
class GimapiSession {
public:
    GimapiSession();
    ~GimapiSession();

    GimapiSession(const GimapiSession &) = delete;
    GimapiSession &operator=(const GimapiSession &) = delete;

    bool is_loaded() const { return impl_ != nullptr; }

    /* Return GIMAPI service level string (e.g. "03.07.00 (PTF: 43, EPTF: 043)") */
    std::string version();

    /* Discover cataloged zones from GLOBALZONE ZONEINDEX */
    std::vector<ZoneRecord> fetch_zone_index(const std::string &csi);

    /* Query a single zone and append matching entries to `out`.
       Returns 0 on success (including RC=4 CC=32000 no-match), else GIMAPI RC. */
    int query_zone(const std::string &csi,
                   const std::string &zone,
                   const std::string &ent,
                   const std::string &subent,
                   const std::string &filter,
                   std::vector<CsiEntry> &out,
                   bool show_progress = false);

    /* Discover all entry types and counts in a zone */
    std::vector<TypeCount> list_types(const std::string &csi,
                                      const std::string &zone,
                                      bool show_progress = false);

    /* Discover all distinct, sorted SOURCEIDs in a zone */
    std::vector<std::string> list_sourceids(const std::string &csi,
                                            const std::string &zone,
                                            bool show_progress = false);

private:
    struct Impl;
    Impl *impl_;
};

#endif /* SMPEQ_GIMAPI_HPP */
