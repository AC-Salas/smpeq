/* ==================================================================== */
/*                                                                      */
/*  Module Name: gimapi.hpp                                             */
/*  Description: RAII wrapper and pure C++ data models for IBM GIMAPI.  */
/*               Isolates all GIMHC370 / OS-linkage details inside      */
/*               gimapi.cpp so the rest of smpeq stays portable C++.    */
/*                                                                      */
/* ==================================================================== */

#ifndef SMPEQ_GIMAPI_HPP
#define SMPEQ_GIMAPI_HPP

#include <string>
#include <utility>
#include <vector>

/* Cataloged zone metadata parsed from GLOBALZONE ZONEINDEX */
struct ZoneRecord {
    std::string name;   /* Zone name (e.g., "GLOBAL", "MVST100") */
    std::string type;   /* Zone type ("GLOBAL", "TARGET", or "DLIB") */
    std::string csi;    /* Underlying CSI dataset name */
};

/* Entry type name and entry count within a single zone */
struct TypeCount {
    std::string type;   /* SMP/E entry type (e.g., "SYSMOD", "MOD", "LMOD") */
    int count;          /* Number of entries of this type in the zone */

    TypeCount() : count(0) {}
    TypeCount(const std::string &t, int c) : type(t), count(c) {}
};

typedef std::pair<std::string, std::vector<std::string> > SubentryPair;

/* Nested VER(nnn) block inside an SMP/E entry (e.g., SYSMOD VER(001)) */
struct VerBlock {
    std::string vernum;                   /* Version number (e.g., "001") */
    std::vector<SubentryPair> subentries; /* Subentries scoped to this VER block */
};

/*
 * Pure C++ representation of a GIMAPI CSI_ENTRY record.
 * All data is copied out of GIMAPI-managed storage before GIMAPI FREE runs,
 * allowing callers to sort, filter, or format entries across zones safely.
 */
struct CsiEntry {
    std::string zone;                     /* Zone name where this entry resides */
    std::string etype;                    /* Entry type (e.g., "SYSMOD", "DDDEF") */
    std::string name;                     /* Entry name (e.g., "UJ00001") */
    std::vector<SubentryPair> subentries; /* Top-level subentries (key -> values) */
    std::vector<VerBlock> ver_blocks;     /* Nested VER(...) subentry blocks */

    /* Return values for the first matching top-level subentry key, or nullptr */
    const std::vector<std::string> *find_subentry(const std::string &key) const;

    /* Extract owning FMID from VER blocks, top-level FMID, or HOLDFMID */
    std::string find_fmid() const;
};

/* ---------------- String Utilities ---------------- */

/* Return an uppercase copy of s */
std::string to_upper(std::string s);

/* Copy src up to len bytes, stripping leading/trailing whitespace and NULs */
std::string trim_copy(const char *src, size_t len);

/* Trim leading and trailing whitespace/NULs from s */
std::string trim_copy(const std::string &s);

/*
 * RAII session managing the dynamically fetched IBM GIMAPI module.
 * Uses the Pimpl idiom to hide GIMHC370 packed structs and OS-linkage
 * declarations from callers. Fetches "GIMAPI  " on construction and
 * releases it automatically on destruction.
 */
class GimapiSession {
public:
    GimapiSession();
    ~GimapiSession();

    /* Return true if GIMAPI was successfully fetched into memory */
    bool is_loaded() const { return impl_ != nullptr; }

    /* Query GIMAPI service level (e.g., "03.07.00 (PTF: 43, EPTF: 043)") */
    std::string version();

    /* Query GLOBALZONE ZONEINDEX to discover all cataloged zones in csi */
    std::vector<ZoneRecord> fetch_zone_index(const std::string &csi);

    /*
     * Execute a GIMAPI QUERY in a single zone and append results to out.
     * Passing an empty subent queries all subentries ('*' with blank fallback).
     * Returns 0 on success (including RC=4 CC=32000 no-match), else GIMAPI RC.
     */
    int query_zone(const std::string &csi,
                   const std::string &zone,
                   const std::string &ent,
                   const std::string &subent,
                   const std::string &filter,
                   std::vector<CsiEntry> &out,
                   bool show_progress = false,
                   bool include_subentries = true,
                   const std::string &progress_label = "");

    /* Discover all entry types and entry counts present in zone */
    std::vector<TypeCount> list_types(const std::string &csi,
                                      const std::string &zone,
                                      bool show_progress = false,
                                      const std::string &progress_label = "");

    /* Discover all distinct, alphabetically sorted SOURCEIDs in zone */
    std::vector<std::string> list_sourceids(const std::string &csi,
                                            const std::string &zone,
                                            bool show_progress = false,
                                            const std::string &progress_label = "");

private:
    GimapiSession(const GimapiSession &);
    GimapiSession &operator=(const GimapiSession &);

    struct Impl;
    Impl *impl_;
};

#endif /* SMPEQ_GIMAPI_HPP */
