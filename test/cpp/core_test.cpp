#include "viaf/cluster.hpp"
#include "viaf/id.hpp"
#include "viaf/isni.hpp"
#include "viaf/ror.hpp"
#include "viaf/scholarly.hpp"
#include "viaf/xml.hpp"

#include <cassert>
#include <iostream>
#include <string>

static void TestIds() {
	assert(viaf::IsValidId("50566653"));
	assert(viaf::IsValidId("https://viaf.org/viaf/50566653/"));
	assert(viaf::IsValidId("http://www.viaf.org/viaf/50566653/rdf.xml"));
	assert(viaf::IsValidId("viaf:50566653#fragment"));
	assert(!viaf::IsValidId(""));
	assert(!viaf::IsValidId("0"));
	assert(!viaf::IsValidId("050566653"));
	assert(!viaf::IsValidId("abc123"));
	assert(!viaf::IsValidId("12345678901234567890123")); // 23 digits > 22

	std::string out;
	assert(viaf::NormalizeId("https://viaf.org/viaf/50566653/viaf.xml", out));
	assert(out == "50566653");
	assert(viaf::ToUri("50566653", out));
	assert(out == "https://viaf.org/viaf/50566653");

	assert(viaf::MatchKey("Dvořák, Antonín, 1841-1904") == "dvorak antonin 1841 1904");
	assert(viaf::MatchKey("O'Brien, Patrick — Jr.") == "obrien patrick jr");
	assert(viaf::MatchKey("Goethe, Johann Wolfgang von") == "goethe johann wolfgang von");
	assert(viaf::MatchKey("Straßburg") == "strassburg");
}

static void TestClusterXmlAndEntities() {
	const std::string line =
	    "50566653\t<ns1:VIAFCluster xmlns:ns1=\"http://viaf.org/viaf/terms#\">"
	    "<ns1:viafID>50566653</ns1:viafID>"
	    "<ns1:nameType>Personal</ns1:nameType>"
	    "<ns1:birthDate>1841-09-08</ns1:birthDate>"
	    "<ns1:deathDate>1904-05-01</ns1:deathDate>"
	    "<ns1:dateType>lived</ns1:dateType>"
	    "<ns1:nationalityOfEntity><ns1:data><ns1:text>CZ</ns1:text></ns1:data></ns1:nationalityOfEntity>"
	    "<ns1:languageOfEntity><ns1:data><ns1:text>cze</ns1:text></ns1:data></ns1:languageOfEntity>"
	    "<ns1:sources>"
	    "<ns1:source nsid=\"n81033190\">LC|n81033190</ns1:source>"
	    "<ns1:source nsid=\"11852836X\">DNB|11852836X</ns1:source>"
	    "</ns1:sources>"
	    "<ns1:xLinks><ns1:xLink>https://www.wikidata.org/wiki/Q10912</ns1:xLink></ns1:xLinks>"
	    "<ns1:mainHeadings>"
	    "<ns1:data><ns1:text>Dvo&#345;&#225;k, Anton&#xED;n</ns1:text>"
	    "<ns1:sources><ns1:s>LC</ns1:s><ns1:s>DNB</ns1:s></ns1:sources>"
	    "<ns1:languages><ns1:l>cze</ns1:l></ns1:languages>"
	    "<ns1:scripts><ns1:script>Latn</ns1:script></ns1:scripts></ns1:data>"
	    "</ns1:mainHeadings>"
	    "<ns1:titles><ns1:work><ns1:text>New World &amp; Other Works</ns1:text>"
	    "<ns1:sources><ns1:s>LC</ns1:s></ns1:sources></ns1:work></ns1:titles>"
	    "</ns1:VIAFCluster>";

	viaf::ParsedCluster parsed;
	viaf::ParseClusterXml(line.data(), line.size(), parsed);
	assert(parsed.cluster.viaf_id == "50566653");
	assert(parsed.cluster.name_type == "Personal");
	assert(parsed.cluster.birth_date == "1841-09-08");
	assert(parsed.cluster.death_date == "1904-05-01");
	assert(parsed.cluster.nationalities == "CZ");
	assert(parsed.cluster.languages == "cze");
	assert(parsed.cluster.source_count == 3);
	assert(parsed.cluster.heading_count == 1);
	assert(parsed.cluster.work_count == 1);

	assert(parsed.headings[0].heading == "Dvořák, Antonín");
	assert(parsed.headings[0].match_key == "dvorak antonin");
	assert(parsed.headings[0].sources == "LC; DNB");
	assert(parsed.headings[0].scripts == "Latn");

	assert(parsed.sources[0].source_code == "LC");
	assert(parsed.sources[0].local_id == "n81033190");
	assert(parsed.sources[0].nsid == "n81033190");
	assert(parsed.sources[2].source_code == "WKP");
	assert(parsed.sources[2].local_id == "Q10912");

	assert(parsed.works[0].title == "New World & Other Works");

	const std::string title_line = "<VIAFCluster><viafID>50566653</viafID>"
	                               "<titles><work><title>Symphony No. 9</title><text>Fallback Title</text>"
	                               "<sources><s>LC</s></sources></work></titles></VIAFCluster>";
	viaf::ParsedCluster parsed_title;
	viaf::ParseClusterXml(title_line.data(), title_line.size(), parsed_title);
	assert(parsed_title.works.size() == 1);
	assert(parsed_title.works[0].title == "Symphony No. 9");
	assert(parsed_title.works[0].sources == "LC");
}

static void TestRedirectAndDoctype() {
	const std::string redir =
	    "<!DOCTYPE VIAFCluster [<!ENTITY bomb \"x\">]>"
	    "<VIAFCluster><viafID>99999999</viafID><redirect><viafID>50566653</viafID></redirect></VIAFCluster>";
	viaf::ParsedCluster parsed;
	viaf::ParseClusterXml(redir.data(), redir.size(), parsed);
	assert(parsed.cluster.viaf_id == "99999999");
	assert(parsed.cluster.redirect_to == "50566653");
	assert(parsed.redirects.size() == 1);
	assert(parsed.redirects[0].old_viaf_id == "99999999");
	assert(parsed.redirects[0].new_viaf_id == "50566653");

	bool threw = false;
	try {
		const std::string bad = "<VIAFCluster><viafID>&bomb;</viafID></VIAFCluster>";
		viaf::ParseClusterXml(bad.data(), bad.size(), parsed);
	} catch (const viaf::XmlError &) {
		threw = true;
	}
	assert(threw);
}

static void TestLinks() {
	viaf::LinkRow row;
	assert(!viaf::ParseLinkLine("# comment", row));
	assert(!viaf::ParseLinkLine("   ", row));
	assert(!viaf::ParseLinkLine("missing-tab", row));
	assert(!viaf::ParseLinkLine("0000\tLC|bad", row));

	assert(viaf::ParseLinkLine("50566653\tLC|n81033190", row));
	assert(row.viaf_id == "50566653");
	assert(row.source_code == "LC");
	assert(row.local_id == "n81033190");

	assert(viaf::ParseLinkLine("https://viaf.org/viaf/50566653\thttps://orcid.org/0000-0002-1825-0097", row));
	assert(row.viaf_id == "50566653");
	assert(row.source_code == "ORCID");
	assert(row.local_id == "0000-0002-1825-0097");
}

static void TestIsni() {
	assert(viaf::IsValidIsni("0000 0001 2103 2683"));
	assert(viaf::IsValidIsni("https://www.isni.org/isni/0000-0001-2103-2683/"));
	assert(viaf::IsValidIsni("isni:0000 0001 2348 0690"));
	assert(!viaf::IsValidIsni("0000 0001 2103 2684"));
	assert(!viaf::IsValidIsni("bad"));

	std::string out;
	assert(viaf::NormalizeIsni("https://www.isni.org/isni/0000-0001-2103-2683/", out));
	assert(out == "0000000121032683");
	assert(viaf::CanonicalIsniUri("isni:0000 0001 2348 0690", out));
	assert(out == "https://isni.org/isni/0000000123480690");

	const std::string xml =
	    "<searchRetrieveResponse><records><record><recordData><responseRecord>"
	    "<ISNIAssigned><isniUnformatted>0000000121032683</isniUnformatted>"
	    "<ISNIMetadata><identity><personOrFiction>"
	    "<personalName><surname>Dvo&#345;&#225;k</surname><forename>Anton&#xED;n</forename>"
	    "<nameUse>public</nameUse><script>Latn</script></personalName>"
	    "<creativeActivity><titleOfWork><title>Symphony No. 9</title><role>composer</role>"
	    "<medium>music</medium></titleOfWork></creativeActivity>"
	    "<birthDate>1841</birthDate><deathDate>1904</deathDate><nationality>CZ</nationality>"
	    "</personOrFiction></identity>"
	    "<sources><codeOfSource>VIAF</codeOfSource><sourceIdentifier>50566653</sourceIdentifier></sources>"
	    "<externalInformation><information>Wikidata</information>"
	    "<URI>https://www.wikidata.org/wiki/Q1192</URI></externalInformation>"
	    "</ISNIMetadata></ISNIAssigned></responseRecord></recordData></record></records></searchRetrieveResponse>";
	std::vector<viaf::ParsedIsniRecord> recs;
	viaf::ParseIsniRecordsXml(xml.data(), xml.size(), recs);
	assert(recs.size() == 1);
	assert(recs[0].record.isni == "0000000121032683");
	assert(recs[0].record.entity_type == "person");
	assert(recs[0].record.status == "assigned");
	assert(recs[0].record.birth_date == "1841");
	assert(recs[0].record.death_date == "1904");
	assert(recs[0].record.nationality == "CZ");
	assert(recs[0].record.name_count == 1);
	assert(recs[0].record.source_count == 2);
	assert(recs[0].record.creation_count == 1);
	assert(recs[0].names[0].name == "Dvořák, Antonín");
	assert(recs[0].names[0].is_preferred);
	assert(recs[0].names[0].match_key == "dvorak antonin");
	assert(recs[0].sources[0].source_code == "VIAF");
	assert(recs[0].sources[0].local_id == "50566653");
	assert(recs[0].sources[1].uri == "https://www.wikidata.org/wiki/Q1192");
	assert(recs[0].creations[0].title == "Symphony No. 9");
}

static void TestScholarly() {
	std::string out;
	assert(viaf::NormalizeDoi("https://doi.org/10.1000/XYZ123", out) && out == "10.1000/xyz123");
	assert(viaf::CanonicalDoiUri("doi:10.1000/XYZ", out) && out == "https://doi.org/10.1000/xyz");
	assert(!viaf::IsValidDoi("bad"));
	assert(viaf::IsValidOci("oci:06101-06102"));
	assert(!viaf::IsValidOci("abc-123"));
	assert(viaf::IsValidOmid("omid:br/06101"));
	assert(!viaf::IsValidOmid("omid:1/abc"));
	assert(viaf::NormalizePmid("https://pubmed.ncbi.nlm.nih.gov/12345678/", out) && out == "12345678");
	assert(viaf::NormalizeArxiv("https://arxiv.org/abs/2401.12345V2", out) && out == "2401.12345v2");
	assert(viaf::NormalizeArxiv("arxiv:hep-th/9901001.pdf", out) && out == "hep-th/9901001");
	assert(viaf::IsValidIssn("2049-3630"));
	assert(viaf::NormalizeIssn("03178471", out) && out == "0317-8471");
	assert(!viaf::IsValidIssn("2049-3631"));
	assert(viaf::NormalizeOpenAlexId("https://api.openalex.org/works/w2741809807", out) && out == "W2741809807");
	assert(viaf::ReconstructOpenAlexAbstract("{\"world\":[1],\"Hello\":[0]}") == "Hello world");

	viaf::ParsedCrossrefWork cr;
	viaf::ParseCrossrefWorkJson(
	    "{\"DOI\":\"10.1000/XYZ\",\"title\":[\"T\"],\"issued\":{\"date-parts\":[[2026]]},"
	    "\"author\":[{\"given\":\"A\",\"family\":\"B\",\"ORCID\":\"https://orcid.org/0000-0002-1825-0097\"}]}",
	    cr);
	assert(cr.work.doi == "10.1000/xyz");
	assert(cr.work.has_published_year && cr.work.published_year == 2026);
	assert(cr.authors.size() == 1 && cr.authors[0].orcid == "0000-0002-1825-0097");

	viaf::ParsedDataciteRecord dc;
	viaf::ParseDataciteRecordJson(
	    "{\"id\":\"10.5281/ZENODO.1\",\"attributes\":{\"titles\":[{\"title\":\"D\"}],\"publicationYear\":2026,"
	    "\"publisher\":{\"name\":\"Zenodo\"}}}",
	    dc);
	assert(dc.record.doi == "10.5281/zenodo.1");
	assert(dc.record.publisher == "Zenodo");

	viaf::S2agPaperRow s2;
	viaf::ParseS2agPaperJson("{\"corpusid\":42,\"externalids\":{\"DOI\":\"10.1000/XYZ\",\"PubMed\":\"99\"}}", s2);
	assert(s2.has_corpus_id && s2.corpus_id == 42 && s2.doi == "10.1000/xyz" && s2.pmid == "99");

	viaf::OpenAlexWorkRow oa;
	viaf::ParseOpenAlexWorkJson("{\"id\":\"https://openalex.org/W42\",\"doi\":\"https://doi.org/10.1000/XYZ\","
	                            "\"abstract_inverted_index\":{\"link\":[1],\"Works\":[0]}}",
	                            oa);
	assert(oa.openalex_id == "W42" && oa.doi == "10.1000/xyz" && oa.abstract_text == "Works link");

	viaf::OpenCitationsEdgeRow oc;
	assert(!viaf::ParseOpenCitationsCsvLine("oci,citing,cited,creation,timespan,journal_sc,author_sc", oc));
	assert(viaf::ParseOpenCitationsCsvLine("1-2,\"omid:br/061 doi:10.1000/XYZ\",\"doi:10.1000/ABC\",2026-01,P1Y,no,yes",
	                                       oc));
	assert(oc.citing_doi == "10.1000/xyz" && oc.cited_doi == "10.1000/abc" && !oc.journal_sc && oc.author_sc);
}

static void TestRor() {
	std::string out;
	assert(viaf::IsValidRorId("https://ror.org/00pjdza24"));
	assert(viaf::NormalizeRorId("http://www.ror.org/00PJDZA24/", out) && out == "00pjdza24");
	assert(viaf::CanonicalRorUri("ror:01an7q238", out) && out == "https://ror.org/01an7q238");
	assert(!viaf::IsValidRorId("00pjdza25"));
	assert(!viaf::IsValidRorId("bad"));

	std::vector<viaf::ParsedRorOrg> orgs;
	viaf::ParseRorOrgsJson(
	    "[{\"id\":\"https://ror.org/00pjdza24\",\"status\":\"active\",\"types\":[\"education\"],"
	    "\"established\":1868,\"domains\":[\"universityofcalifornia.edu\"],"
	    "\"names\":[{\"value\":\"University of California System\",\"types\":[\"ror_display\"],\"lang\":\"en\"}],"
	    "\"external_ids\":[{\"type\":\"isni\",\"all\":[\"0000 0001 2348 0690\"],\"preferred\":null}],"
	    "\"admin\":{\"last_modified\":{\"date\":\"2022-10-18\",\"schema_version\":\"2.1\"}}}]",
	    orgs);
	assert(orgs.size() == 1);
	assert(orgs[0].org.ror_id == "00pjdza24");
	assert(orgs[0].org.display_name == "University of California System");
	assert(orgs[0].org.schema_version == "2.1");
	assert(orgs[0].org.external_id_count == 1);
	assert(orgs[0].names[0].match_key == "university of california system");
	assert(orgs[0].domains[0].domain == "universityofcalifornia.edu");
}

int main() {
	TestIds();
	TestClusterXmlAndEntities();
	TestRedirectAndDoctype();
	TestLinks();
	TestIsni();
	TestRor();
	TestScholarly();
	std::cout << "viaf core_test: all assertions passed\n";
	return 0;
}
