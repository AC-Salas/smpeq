/* ==================================================================== */
/*                                                                      */
/*  Module Name: output.hpp                                             */
/*  Description: Presentation layer for smpeq. Formats ZoneRecord,      */
/*               TypeCount, SOURCEID, and CsiEntry collections as       */
/*               tables, detail cards, RFC 4180 CSV, or JSON.           */
/*                                                                      */
/* ==================================================================== */

#ifndef SMPEQ_OUTPUT_HPP
#define SMPEQ_OUTPUT_HPP

#include "gimapi.hpp"
#include <string>
#include <vector>

/* Supported output presentation formats */
enum OutputFormat {
    FORMAT_PIPE   = 0,  /* Pipe-delimited summary table (default) */
    FORMAT_CSV    = 1,  /* RFC 4180 comma-separated values */
    FORMAT_JSON   = 2,  /* Pretty-printed JSON array */
    FORMAT_DETAIL = 3   /* Full subentry detail card (single zone + single entry) */
};

/* Entry type count tagged with its owning zone name */
struct ZoneTypeCount {
    std::string zone;
    std::string type;
    int count;

    ZoneTypeCount() : count(0) {}
    ZoneTypeCount(const std::string &z, const std::string &t, int c)
        : zone(z), type(t), count(c) {}
};

/* SOURCEID tagged with its owning zone name */
struct ZoneSourceId {
    std::string zone;
    std::string sourceid;

    ZoneSourceId() {}
    ZoneSourceId(const std::string &z, const std::string &s)
        : zone(z), sourceid(s) {}
};

/* Print cataloged zones in the requested format */
void print_zones(const std::vector<ZoneRecord> &zones, OutputFormat fmt);

/* Print entry types and counts across one or more zones in the requested format */
void print_types(const std::vector<ZoneTypeCount> &types, OutputFormat fmt);

/* Print distinct SOURCEIDs across one or more zones in the requested format */
void print_sourceids(const std::vector<ZoneSourceId> &sourceids, OutputFormat fmt);

/*
 * Print queried CSI entries in the requested format.
 * zone_type is an optional label (e.g. "TARGET", "DLIB") shown in FORMAT_DETAIL.
 */
void print_entries(const std::vector<CsiEntry> &entries,
                   OutputFormat fmt,
                   const std::string &zone_type = "");

#endif /* SMPEQ_OUTPUT_HPP */
