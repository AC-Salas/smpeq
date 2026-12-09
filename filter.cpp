/* ==================================================================== */
/*                                                                      */
/*  Module Name: filter.cpp                                             */
/*  Description: Make GIMAPI filter functionality easier to use.        */
/*                                                                      */
/* ==================================================================== */

#include "filter.hpp"
#include "gimapi.hpp"
#include <vector>

namespace {
    /* translate easy to use/remember keywords into GIMAPI keywords */
    std::string map_friendly_key(const std::string &raw_key) {
        std::string k = to_upper(trim_copy(raw_key));
        if (k == "TYPE")    return "SMODTYPE";
        if (k == "DATE")    return "INSTALLDATE";
        if (k == "TIME")    return "INSTALLTIME";
        if (k == "NAME")    return "ENAME";
        if (k == "VOL")     return "VOLUME";
        if (k == "DSN")     return "DATASET";
        if (k == "SRCID")   return "SOURCEID";
        return k;
    }

    /* check for GIMAPI boolean keyword */
    bool is_boolean_shorthand(const std::string &upper_key) {
        return upper_key == "BYPASS" ||
               upper_key == "ERROR"  ||
               upper_key == "APPLY"  ||
               upper_key == "ACCEPT" ||
               upper_key == "RESTORE"||
               upper_key == "JCLIN";
    }

    /* trim, uppercase and enclose filter value in quotes */
    std::string quote_gimapi_value(const std::string &val) {
        std::string trimmed = trim_copy(val);
        if (trimmed.size() >= 2 &&
            trimmed[0] == '\'' &&
            trimmed[trimmed.size() - 1] == '\'') {
            return trimmed;
        }
        std::string upper = to_upper(trimmed);
        std::string escaped;
        escaped.reserve(upper.size() + 2);
        escaped.push_back('\'');
        for (size_t i = 0; i < upper.size(); ++i) {
            if (upper[i] == '\'') {
                escaped.append("''");
            } else {
                escaped.push_back(upper[i]);
            }
        }
        escaped.push_back('\'');
        return escaped;
    }

    /* splits comma-separated filter strings into quoted clauses */
    std::vector<std::string> split_clauses(const std::string &input) {
        std::vector<std::string> clauses;
        std::string current;
        bool in_quotes = false;

        for (size_t i = 0; i < input.size(); ++i) {
            char c = input[i];
            if (c == '\'') {
                in_quotes = !in_quotes;
                current.push_back(c);
            } else if (c == ',' && !in_quotes) {
                std::string trimmed = trim_copy(current);
                if (!trimmed.empty()) clauses.push_back(trimmed);
                current.clear();
            } else {
                current.push_back(c);
            }
        }
        std::string trimmed = trim_copy(current);
        if (!trimmed.empty()) clauses.push_back(trimmed);
        return clauses;
    }

    /* parse clause to rewrite key (operator) value, or handle boolean shorthands */
    std::string translate_clause(const std::string &clause) {
        static const char *kOps[] = { ">=", "<=", "!=", "=", ">", "<" };
        static const size_t kNumOps = sizeof(kOps) / sizeof(kOps[0]);

        for (size_t i = 0; i < kNumOps; ++i) {
            std::string op(kOps[i]);
            size_t pos = clause.find(op);
            if (pos != std::string::npos) {
                std::string key = map_friendly_key(clause.substr(0, pos));
                std::string val = quote_gimapi_value(clause.substr(pos + op.size()));
                return key + op + val;
            }
        }

        std::string upper = map_friendly_key(clause);
        if (is_boolean_shorthand(upper)) {
            return upper + "='YES'";
        }
        return clause;
    }
}

/* Passes modified clauses or native GIMAPI expressions */
std::string translate_friendly_filter(const std::string &input) {
    std::string trimmed = trim_copy(input);
    if (trimmed.empty()) return std::string();

    /* Native GIMAPI filter passthrough */
    if (trimmed.find('\'') != std::string::npos ||
        trimmed.find('&')  != std::string::npos ||
        trimmed.find('|')  != std::string::npos) {
        return trimmed;
    }

    std::vector<std::string> clauses = split_clauses(trimmed);
    std::string out;
    for (size_t i = 0; i < clauses.size(); ++i) {
        if (i > 0) out.append(" & ");
        out.append(translate_clause(clauses[i]));
    }
    return out;
}
