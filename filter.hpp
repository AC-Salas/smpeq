/* ==================================================================== */
/*                                                                      */
/*  Module Name: filter.hpp                                             */
/*  Description: Friendly CLI filter translator for GIMAPI QUERY        */
/*               expressions.                                           */
/*                                                                      */
/* ==================================================================== */

#ifndef SMPEQ_FILTER_HPP
#define SMPEQ_FILTER_HPP

#include <string>

/*
 * Translate friendly CLI filter shorthand into native GIMAPI syntax.
 *
 * Converts comma-separated clauses (e.g., "date>=26101,type=ptf,bypass")
 * into GIMAPI expressions ("INSTALLDATE>='26101' & SMODTYPE='PTF' & BYPASS='YES'").
 * Expressions that already contain quotes or logical operators ('&', '|')
 * are passed through unchanged.
 */
std::string translate_friendly_filter(const std::string &input);

#endif /* SMPEQ_FILTER_HPP */
