// (2.2.0) The TeX import: revy manuscripts to scene files. The manuscripts
// here are made up, in the shape of real ones.

#include <doctest/doctest.h>
#include "helpers.hpp"
#include "core/TexReader.hpp"
#include <algorithm>

using namespace SatyrAV;
using SatyrTest::ParseScene;
using SatyrTest::TempDir;

namespace{

const std::string PREAMBLE =
	"\\documentclass[a4paper,11pt]{article}\n\n\\usepackage{revy}\n"
	"\\usepackage[utf8]{inputenc}\n\\usepackage[danish]{babel}\n\n"
	"\\revyname{TestRevyen}\n\\revyyear{2026}\n\\version{0.1}\n";

std::string Song(const std::string& body, const std::string& title = "Titel"){
	return PREAMBLE + "\\eta{$4$ minutter}\n\\status{Ikke færdig}\n\n\\title{" + title + "}\n"
		"\\author{Forfatter}\n\\melody{Kunstner: ``Originaltitel''}\n\n"
		"\\begin{document}\n\\maketitle\n\n\\begin{roles}\n"
		"\\role{S}[Skuespiller] Rolleforklaring\n\\end{roles}\n\n"
		"\\begin{song}\n" + body + "\\end{song}\n\\end{document}\n";
}

std::string Commands(const std::string& body){
	const std::string ngk = TexReader::ToNgk(TexReader::Read(Song(body)));
	const std::string head = "[Commands]\n";
	return ngk.substr(ngk.find(head) + head.size());
}

std::string Slurp(const std::string& path){
	std::ifstream in(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(in), {});
}

bool Has(const std::vector<std::string>& v, const std::string& part){
	return std::any_of(v.begin(), v.end(), [&](const std::string& s){
		return s.find(part) != std::string::npos; });
}

} // namespace

TEST_CASE("TeX: the default song"){
	CHECK(TexReader::ToNgk(TexReader::Read(Song(
		"  \\sings{S} Denne sang rimer knapt\n\n  \\sings{S}[omkv] Ringe akt\n\n"))) ==
		"[Options]\nbc = black\n\n"
		"[Backstage]\n"
		"Name         = Titel\n"
		"ExpectedTime = 4m0s\n"
		"Actors       = [\"Skuespiller\"]\n"
		"Ninjas       = [\"\"]\n\n"
		"[Commands]\n"
		"text \"Denne sang rimer knapt\"\n\n"
		"clearText\ntext \"Ringe akt\"\n\n"
		"# End of song\nclearText\n");
}

TEST_CASE("TeX: what is written parses, with no warnings"){
	const Scene s = ParseScene(TexReader::ToNgk(TexReader::Read(Song(
		"\\sings{S}[Vers]\nLinje 1\nEn \"citeret\" linje & mere # her\nGod's & ´ting´\n"))));
	CHECK(s.warnings.empty());
	CHECK(s.backstage.name == "Titel");
	CHECK(s.backstage.expectedSeconds == 240);
	REQUIRE(s.backstage.actors.size() == 1);
	CHECK(s.backstage.ninjas.empty());
	REQUIRE(s.commands.size() == 5);
	CHECK(s.commands[1].argument == "En ”citeret” linje & mere # her");
	CHECK(s.commands[2].type == CommandType::ClearText);
	CHECK(s.commands[3].argument == "God's & ´ting´");
	CHECK(s.commands[4].type == CommandType::ClearText);
}

TEST_CASE("TeX: a block per \\sings, a line per line"){
	CHECK(Commands("\\sings{A}[Intro]\n  Første\n  Anden\n\nTredje\n\n\\sings{B}[Vers]\nFjerde\n\\sings{Alle}\nFemte\n") ==
		"text \"Første\"\ntext \"Anden\"\nclearText\ntext \"Tredje\"\n\n"
		"clearText\ntext \"Fjerde\"\n\n"
		"clearText\ntext \"Femte\"\n\n"
		"# End of song\nclearText\n");
}

TEST_CASE("TeX: at most two lines on the slave at a time"){
	CHECK(Commands("\\sings{A}\n1\n2\n3\n4\n5\n\\sings{B}\n6\n") ==
		"text \"1\"\ntext \"2\"\nclearText\ntext \"3\"\ntext \"4\"\nclearText\ntext \"5\"\n\n"
		"clearText\ntext \"6\"\n\n# End of song\nclearText\n");
	// Two lines exactly: one clearText, not two.
	CHECK(Commands("\\sings{A}\n1\n2\n\\sings{B}\n3\n") ==
		"text \"1\"\ntext \"2\"\n\nclearText\ntext \"3\"\n\n# End of song\nclearText\n");
	// Stage directions don't count.
	CHECK(Commands("\\sings{A}\n1\n\\scene{Lys}\n2\n") ==
		"text \"1\"\n# Lys\ntext \"2\"\n\n# End of song\nclearText\n");
	// Every screenful parses as two text cues and a clear.
	const Scene s = ParseScene(TexReader::ToNgk(TexReader::Read(Song("\\sings{A}\n1\n2\n3\n4\n5\n"))));
	int run = 0, most = 0;
	for(const auto& c : s.commands){
		if(c.type == CommandType::Text) most = std::max(most, ++run);
		else if(c.type == CommandType::ClearText) run = 0;
	}
	CHECK(most == TexReader::MAX_LINES_ON_SCREEN);
}

TEST_CASE("TeX: stage directions are comments, echoes are sung"){
	// A long bracket, also over several lines; a bracket that is all of a
	// block; and an ordinary line with brackets in it.
	CHECK(Commands("\\sings{A}[Vers]\nVi synger (hey, hey)\n(hey, hey)\n"
		"(Her kommer alle danserne ind på scenen fra begge sider \nmed hver sin ballon i hånden)\nIgen!\n"
		"\\sings{Alle}[Guitar solo]\n(Dans)\n\\sings{}[Outro]\n(Som i originalen)\n") ==
		"text \"Vi synger (hey, hey)\"\ntext \"(hey, hey)\"\n"
		"# (Her kommer alle danserne ind på scenen fra begge sider med hver sin ballon i hånden)\n"
		"clearText\ntext \"Igen!\"\n\n# (Dans)\n\n# (Som i originalen)\n\n# End of song\nclearText\n");
	CHECK(Commands("\\sings{A}\nEn \\act{vinker} to\n\\scene{Lys ned}\nTre\n") ==
		"text \"En to\"\n# Lys ned\ntext \"Tre\"\n\n# End of song\nclearText\n");
	// A bracket that is never closed doesn't swallow what follows.
	CHECK(Commands("\\sings{A}\n(En\nTo\n") == "text \"(En\"\ntext \"To\"\n\n# End of song\nclearText\n");
}

TEST_CASE("TeX: LaTeX in the lyrics"){
	auto one = [](const std::string& line){
		const std::string c = Commands("\\sings{A}\n" + line + "\n");
		return c.substr(0, c.find("\n\n"));
	};
	CHECK(one("50\\% af \\emph{alt} \\& mere") == "text \"50% af alt & mere\"");
	CHECK(one("``Hej'' --- sagde~han") == "text \"“Hej” — sagde han\"");
	CHECK(one("R\\o d gr\\o d") == "text \"Rød grød\"");
	CHECK(one("Vent\\dots\nNu") == "text \"Vent…\"\ntext \"Nu\"");
	CHECK(one("En\\\\To") == "text \"En\"\ntext \"To\"");
	CHECK(one("En % note\nTo\n% kun en note\nTre") == "text \"En\"\ntext \"To\"\nclearText\ntext \"Tre\"");
	CHECK(one("Lad $x \\in \\mathbb{R}$") == "text \"Lad x \\in \\mathbb{R}\"");
}

TEST_CASE("TeX: a sketch has no commands"){
	const TexDocument d = TexReader::Read(PREAMBLE + "\\eta{2 min}\n\\title{En sketch}\n\\begin{document}\n\\maketitle\n"
		"\\begin{roles}\n\\role{A}[Anna] Vært\n\\end{roles}\n\\begin{sketch}\n"
		"\\scene{Lys op på $\\mathbb{N}\\cap[4,\\infty)$.}\n\\says{A}[glad] Hej \\act{vinker} alle!\n"
		"\\says{A\\&B} HAHA\n\\end{sketch}\n\\end{document}\n");
	CHECK(d.hasSketch);
	CHECK_FALSE(d.hasSong);
	CHECK(d.problems.empty());
	const Scene s = ParseScene(TexReader::ToNgk(d));
	CHECK(s.commands.empty());
	CHECK(s.warnings.empty());
	CHECK(s.backstage.name == "En sketch");
}

TEST_CASE("TeX: roles"){
	const TexDocument d = TexReader::Read("\\title{T}\\eta{1 min}\\begin{document}\\begin{roles}\n"
		"\\role{I}[Ida] Instruktør\n\\role{I}[Bo] instruktør\n\\role{S1}[Carl] Sanger\n"
		"\\role{S2}[Dorthe E.] Sanger\n\\role{K}[Carl] Kor\n\\role{N}[Finn] Ninja\n"
		"\\role{X}[] Tom\n\\role{Y} Ingen\n\\end{roles}\n\\begin{sketch}\\end{sketch}\\end{document}");
	CHECK(d.actors == std::vector<std::string>{"Carl", "Dorthe E."});
	CHECK(d.ninjas == std::vector<std::string>{"Finn"});
}

TEST_CASE("TeX: times"){
	const std::pair<const char*, int> cases[] = {
		{"4 minutter", 240}, {"$4$ minutter", 240}, {"4", 240}, {"4min", 240}, {"4 min.", 240},
		{"ca. 3 min", 180}, {"3,5 minutter", 210}, {"3.5 min", 210}, {"2½ minut", 150},
		{"2 1/2 min", 150}, {"1/2 minut", 30}, {"90 sekunder", 90}, {"45 seconds", 45}, {"30 sek", 30},
		{"2 minutter og 30 sekunder", 150}, {"2 min 30 sek", 150}, {"2m30s", 150}, {"2m30", 150},
		{"2:30", 150}, {"2:30 minutter", 150}, {"1:02:03", 3723}, {"3-4 minutter", 240},
		{"3--4 minutter", 240}, {"3 til 4 min", 240}, {"to minutter", 120}, {"et minut", 60},
		{"halvandet minut", 90}, {"et halvt minut", 30}, {"1 time", 3600}, {"4 Minutter", 240},
		{"$n$ minutter", -1}, {"", -1}, {"??", -1}, {"kort", -1}, {"$\\infty$ minutter", -1},
		{"0 minutter", -1}, {"en lang sang", -1}, {"99999999999 min", -1}};
	for(const auto& c : cases){
		CAPTURE(c.first);
		CHECK(TexReader::ParseEta(c.first) == c.second);
	}
}

TEST_CASE("TeX: what is missing gets its default"){
	const TexDocument d = TexReader::Read("\\begin{document}\\begin{sketch}Hej\\end{sketch}\\end{document}");
	const std::string ngk = TexReader::ToNgk(d);
	CHECK(ngk.find("Name         = No title found\n") != std::string::npos);
	CHECK(TexReader::SafeFileName("") == "Notitlefound");
	CHECK(ngk.find("ExpectedTime = 69m0s\n") != std::string::npos);
	CHECK(ngk.find("Actors       = [\"\"]\n") != std::string::npos);
	CHECK(Has(d.problems, "no title"));
	CHECK(Has(d.problems, "no time"));
	CHECK(Has(d.problems, "no actors"));
	const Scene s = ParseScene(ngk);
	CHECK(s.warnings.empty());
	CHECK(s.backstage.expectedSeconds == 69 * 60);
	CHECK(s.backstage.actors.empty());

	CHECK(Has(TexReader::Read(Song("", "T")).problems, "no lines"));
	CHECK(Has(TexReader::Read("\\eta{$n$ minutter}").problems, "'n minutter' was not understood"));
	// Not a manuscript at all, or a broken one: never a crash.
	for(const char* junk : {"", "\\", "{", "}", "$", "\\begin{song}", "\\begin{song}\\sings", "\\role[", "\\title{", "\xff\xfe"}){
		CAPTURE(junk);
		CHECK_FALSE(TexReader::ToNgk(TexReader::Read(junk)).empty());
	}
}

TEST_CASE("TeX: awkward titles"){
	CHECK(TexReader::SafeFileName("Bomber på Cafeen?") == "BomberpåCafeen");
	CHECK(TexReader::SafeFileName("a/b\\c: \"d\" <e>|*") == "abcde");
	CHECK(TexReader::SafeFileName("Så  nu...\t") == "Sånu");
	CHECK(TexReader::SafeFileName("???") == "Notitlefound");
	CHECK(TexReader::SafeFileName("../../x") == "....x");
	CHECK(TexReader::SafeFileName("con") == "con_");
	const Scene s = ParseScene(TexReader::ToNgk(TexReader::Read(Song("\\sings{A} x\n", "Sang \\#1; let's go?"))));
	CHECK(s.backstage.name == "Sang #1, let's go?");
	CHECK(s.warnings.empty());
}

TEST_CASE("TeX: CR LF, a byte-order mark and Latin-1"){
	std::string crlf = "\xEF\xBB\xBF" + Song("\\sings{A}\nEn\nTo\n");
	for(size_t i = 0; (i = crlf.find('\n', i)) != std::string::npos; i += 2) crlf.replace(i, 1, "\r\n");
	CHECK(TexReader::ToNgk(TexReader::Read(crlf)) == TexReader::ToNgk(TexReader::Read(Song("\\sings{A}\nEn\nTo\n"))));
	const TexDocument d = TexReader::Read("\\title{Bl\xE5 \xF8l}\n");
	CHECK(d.title == "Blå øl");
}

TEST_CASE("TeX import: never overwrites"){
	TempDir tmp("teximport");
	const std::string p = tmp.Str();
	CHECK_FALSE(TexReader::ImportProject(p, "2026-12-01").folderFound);

	tmp.Write("texfiles/sang.tex", Song("\\sings{A}\nEn\n", "Den sang?"));
	tmp.Write("texfiles/NOTES.txt", "x");
	auto r = TexReader::ImportProject(p, "2026-12-01");
	REQUIRE(r.files.size() == 1);
	CHECK(r.written == 1);
	CHECK(r.files[0].ngk == "Densang.ngk");
	const std::string first = tmp.File("scenes/Densang.ngk");
	REQUIRE(std::filesystem::exists(first));

	SUBCASE("nothing new: nothing is written"){
		r = TexReader::ImportProject(p, "2026-12-02");
		CHECK(r.written == 0);
		CHECK(r.unchanged == 1);
	}
	SUBCASE("a scene edited by hand is kept, the new one gets the date"){
		tmp.Write("scenes/Densang.ngk", "[Commands]\nshow mine.png\n");
		r = TexReader::ImportProject(p, "2026-12-02");
		CHECK(r.files[0].ngk == "Densang_2026-12-02.ngk");
		CHECK(Slurp(first) == "[Commands]\nshow mine.png\n");
		// Again, same day, nothing new.
		CHECK(TexReader::ImportProject(p, "2026-12-02").unchanged == 1);
		CHECK(TexReader::ImportProject(p, "2026-12-03").unchanged == 1);
		// A changed manuscript on the same day, twice.
		tmp.Write("texfiles/sang.tex", Song("\\sings{A}\nTo\n", "Den sang?"));
		CHECK(TexReader::ImportProject(p, "2026-12-02").files[0].ngk == "Densang_2026-12-02-2.ngk");
		tmp.Write("texfiles/sang.tex", Song("\\sings{A}\nTre\n", "Den sang?"));
		CHECK(TexReader::ImportProject(p, "2026-12-02").files[0].ngk == "Densang_2026-12-02-3.ngk");
		CHECK(Slurp(first) == "[Commands]\nshow mine.png\n");
	}
	SUBCASE("the title decides the name, also when two files share one"){
		// Like a sketch called Hotel 2 whose \\title was left as Hotel.
		tmp.Write("texfiles/Hotel.tex", Song("\\sings{A}\nEn\n", "Hotel"));
		tmp.Write("texfiles/Hotel_2.TEX", Song("\\sings{A}\nTo\n", "Hotel"));
		r = TexReader::ImportProject(p, "2026-12-02");
		CHECK(r.written == 2);
		REQUIRE(r.files.size() == 3);
		// In name order: Hotel.tex, Hotel_2.TEX, sang.tex.
		CHECK(r.files[0].ngk == "Hotel.ngk");
		CHECK(r.files[1].ngk == "Hotel_2026-12-02.ngk");
		CHECK(Has(r.files[1].problems, "same title"));
		CHECK_FALSE(std::filesystem::exists(tmp.File("scenes/Hotel_2.ngk")));
	}
}
