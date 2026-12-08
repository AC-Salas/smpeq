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
    FORMAT_DETAIL = 3,  /* Full subentry detail card (single zone + single entry) */
    FORMAT_LIST   = 4   /* Compact ZONE | TYPE | ENTRY listing (-e with no arg) */
};

/* Print cataloged zones in the requested format */
void print_zones(const std::vector<ZoneRecord> &zones, OutputFormat fmt);

/* Print entry types and counts for a zone in the requested format */
void print_types(const std::string &zone,
                 const std::vector<TypeCount> &types,
                 OutputFormat fmt);

/* Print distinct SOURCEIDs for a zone in the requested format */
void print_sourceids(const std::string &zone,
                     const std::vector<std::string> &sourceids,
                     OutputFormat fmt);

/*
 * Print queried CSI entries in the requested format.
 * zone_type is an optional label (e.g. "TARGET", "DLIB") shown in FORMAT_DETAIL.
 */
void print_entries(const std::vector<CsiEntry> &entries,
                   OutputFormat fmt,
                   const std::string &zone_type = "");

#endif /* SMPEQ_OUTPUT_HPP */
