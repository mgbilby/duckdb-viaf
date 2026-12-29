#pragma once

#include <string>
#include <string_view>

namespace viaf {

//! Validates a VIAF cluster identifier.
//! Accepts bare positive decimal digits (1-22 chars, no leading zero),
//! `http(s)://(www.)viaf.org/viaf/<id>`, `viaf:<id>`, optional trailing slash,
//! `/viaf.xml`, `/rdf.xml`, `/marc21.xml`, `/justlinks.json`, `/viaf.jsonld`,
//! `/viaf.json`, `?query`, or `#fragment`.
bool IsValidId(std::string_view input);

//! Extracts and canonicalizes a VIAF ID to bare decimal digits.
//! Returns false (leaving `out` unchanged) if invalid.
bool NormalizeId(std::string_view input, std::string &out);

//! Builds the canonical HTTPS URI `https://viaf.org/viaf/<id>`.
//! Returns false if `input` is not a valid VIAF ID.
bool ToUri(std::string_view input, std::string &out);

//! NACO-inspired match key for deduplicating and joining headings across
//! VIAF, MARC 21 (`marc21`), and ORCID (`yorc`): lowercases ASCII and common
//! Latin diacritics, folds punctuation to spaces, and collapses whitespace.
std::string MatchKey(std::string_view input);

} // namespace viaf
