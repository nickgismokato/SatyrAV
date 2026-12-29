// (2.2.0) for / if / break in scene files, and block forms in macros.
//
// The rule these tests hold: a block is only another way of writing plain
// commands. So nearly every case parses the block and the same scene
// written out by hand, and compares the two.

#include <doctest/doctest.h>
#include "helpers.hpp"
#include "core/ForLoop.hpp"
#include "core/ProjectScanner.hpp"
#include <sstream>

using namespace SatyrAV;
using SatyrTest::ParseScene;
using SatyrTest::TempDir;

namespace{

void Dump(std::ostringstream& o, const Command& c, int depth){
	o << std::string(depth * 2, ' ') << (int)c.type << " arg=" << c.argument
		<< " group=" << c.groupName << " cue=" << c.cueName << " comment=" << c.comment
		<< " unknown=" << c.unknownKeyword << " anim=" << c.animationName
		<< " fade=" << c.fadeInMs << "," << c.fadeOutMs
		<< " dir=" << (int)c.directive << c.directiveFont << c.directiveSize << " runs=";
	for(const auto& r : c.runs) o << "[" << r.text << "|" << r.fontPath << "|" << r.fontSize << "]";
	o << " path=" << c.mods.pathPoints.size() << " particle=" << (int)c.mods.particleType << "\n";
	for(const auto& s : c.subCommands) Dump(o, s, depth + 1);
	for(const auto& s : c.loopBody)    Dump(o, s, depth + 1);
}

std::string DumpOf(const std::string& text){
	const Scene s = ParseScene(text);
	std::ostringstream o;
	for(const auto& c : s.commands) Dump(o, c, 0);
	return o.str();
}

// The same [Commands] twice; line numbers are the only thing that may differ.
void Same(const std::string& block, const std::string& byHand){
	const Scene s = ParseScene("[Commands]\n" + block);
	for(const auto& w : s.warnings) CAPTURE(w.message);
	CHECK(s.warnings.empty());
	CHECK(DumpOf("[Commands]\n" + block) == DumpOf("[Commands]\n" + byHand));
}

bool Warns(const Scene& s, int line, const std::string& part){
	for(const auto& w : s.warnings)
		if(w.lineNumber == line && w.message.find(part) != std::string::npos) return true;
	return false;
}

std::string Shows(int from, int to){
	std::string o;
	for(int i = from; i <= to; i++) o += "show picture" + std::to_string(i) + ".png\n";
	return o;
}

} // namespace

TEST_CASE("for: a hundred pictures"){
	Same("for i in (1,100) do\n\tshow picture.[i].png\nend do\n", Shows(1, 100));
}

TEST_CASE("for: where the index goes in a name"){
	// Both dots belong to the notation...
	Same("for i in (4,4) do\nshow pic.[i].ture.png\nend do\n", "show pic4ture.png\n");
	// ...but the one before a file extension stays.
	Same("for i in (4,4) do\nshow picture.[i].png\nend do\n", "show picture4.png\n");
	Same("for i in (4,4) do\nshow picture.[i].PNG\nend do\n", "show picture4.PNG\n");
	Same("for i in (4,4) do\nplay clip.[i].mp4 100, 200\nend do\n", "play clip4.mp4 100, 200\n");
	Same("for i in (4,4) do\nshow pos([1,2], pic.[i].jpg)\nend do\n", "show pos([1,2], pic4.jpg)\n");
	Same("for i in (4,4) do\nshow \"My dir/pic.[i].png\"\nend do\n", "show \"My dir/pic4.png\"\n");
	Same("for i in (4,4) do\nshow A.[i]./B.[i].png\nend do\n", "show A4/B4.png\n");
	Same("for i in (4,4) do\nshow .[i].png\nend do\n", "show 4.png\n");
	Same("for i in (4,4) do\ntext \"Nr .[i]. of 9\"\nend do\n", "text \"Nr 4 of 9\"\n");
	// An extension that is only the start of a longer name is not one.
	Same("for i in (4,4) do\nshow a.[i].png2.jpg\nend do\n", "show a4png2.jpg\n");
	// No zero-padding.
	Same("for i in (7,7) do\nshow p.[i].png\nend do\n", "show p7.png\n");
}

TEST_CASE("for: any index name, also Danish letters"){
	Same("for toilet in (1,3) do\nshow picture.[toilet].png\nend do\n", Shows(1, 3));
	Same("for tæller_1 in (1,3) do\nshow picture.[tæller_1].png\nend do\n", Shows(1, 3));
}

TEST_CASE("for: steps and direction"){
	Same("for i in (1,6,2) do\nshow a.[i].png\nend do\n", "show a1.png\nshow a3.png\nshow a5.png\n");
	Same("for i in (3,1) do\nshow a.[i].png\nend do\n", "show a3.png\nshow a2.png\nshow a1.png\n");
	Same("for i in (10,1,-4) do\nshow a.[i].png\nend do\n", "show a10.png\nshow a6.png\nshow a2.png\n");
	Same("for i in (-1,1) do\nshow a.[i].png\nend do\n", "show a-1.png\nshow a0.png\nshow a1.png\n");
	Same("for i in ( 2 , 2 ) do # one\nshow a.[i].png\nend do # done\n", "show a2.png\n");
}

TEST_CASE("for: nested, with the outer index inside"){
	Same("for a in (1,2) do\n\tfor b in (1,2) do\n\t\tshow p.[a].-.[b].png\n\tend do\n\tclear\nend do\n",
		"show p1-1.png\nshow p1-2.png\nclear\nshow p2-1.png\nshow p2-2.png\nclear\n");
	// The inner range may use the outer index, either way of writing it.
	Same("for a in (1,3) do\nfor b in (1,a) do\nshow p.[a].[b].png\nend do\nend do\n",
		"show p11.png\nshow p21.png\nshow p22.png\nshow p31.png\nshow p32.png\nshow p33.png\n");
	Same("for a in (2,2) do\nfor b in (1,.[a].) do\nshow p.[b].png\nend do\nend do\n",
		"show p1.png\nshow p2.png\n");
}

TEST_CASE("if: conditions"){
	const std::string pre = "for i in (1,4) do\nshow picture.[i].png\nif i ";
	const std::string post = " do\nclear\nend if\nend do\n";
	auto with = [](std::vector<int> clears){
		std::string o;
		for(int i = 1; i <= 4; i++){
			o += "show picture" + std::to_string(i) + ".png\n";
			for(int c : clears) if(c == i) o += "clear\n";
		}
		return o;
	};
	Same(pre + "== 2" + post, with({2}));
	Same(pre + "!= 2" + post, with({1, 3, 4}));
	Same(pre + "< 2"  + post, with({1}));
	Same(pre + "<= 2" + post, with({1, 2}));
	Same(pre + "> 2"  + post, with({3, 4}));
	Same(pre + ">=2"  + post, with({2, 3, 4}));
	// Two indexes against each other.
	Same("for a in (1,2) do\nfor b in (1,2) do\nif a == b do\nshow p.[a].png\nend if\nend do\nend do\n",
		"show p1.png\nshow p2.png\n");
}

TEST_CASE("break"){
	SUBCASE("ends the loop at that point"){
		Same("for i in (1,9) do\nshow picture.[i].png\nif i == 3 do\nbreak\nend if\nclear\nend do\nclearAll\n",
			"show picture1.png\nclear\nshow picture2.png\nclear\nshow picture3.png\nclearAll\n");
	}
	SUBCASE("only the innermost loop"){
		Same("for a in (1,2) do\nfor b in (1,9) do\nif b > 2 do\nbreak\nend if\nshow p.[a].-.[b].png\nend do\nend do\n",
			"show p1-1.png\nshow p1-2.png\nshow p2-1.png\nshow p2-2.png\n");
	}
	SUBCASE("inside run{} the run is closed, and the scene after it is kept"){
		Same("for i in (1,3) do\nrun{\nshow picture.[i].png\nif i == 2 do\nbreak\nend if\nclear\n}\nend do\ntext \"after\"\n",
			"run{\nshow picture1.png\nclear\n}\nrun{\nshow picture2.png\n}\ntext \"after\"\n");
	}
}

TEST_CASE("for: blocks inside, and for inside blocks"){
	Same("for i in (1,2) do\nrun{\nshow a.[i].png\ntext \"x\"\n}\nend do\n",
		"run{\nshow a1.png\ntext \"x\"\n}\nrun{\nshow a2.png\ntext \"x\"\n}\n");
	Same("for i in (1,2) do\nloop(2, 1){\nshow a.[i].png\n}\nend do\n",
		"loop(2, 1){\nshow a1.png\n}\nloop(2, 1){\nshow a2.png\n}\n");
	Same("for i in (1,2) do\ngroup G.[i].{\nshow a.[i].png\n}\nend do\n",
		"group G1{\nshow a1.png\n}\ngroup G2{\nshow a2.png\n}\n");
	Same("run{\nfor i in (1,2) do\nshow a.[i].png\nend do\n}\n", "run{\nshow a1.png\nshow a2.png\n}\n");
	Same("group G{\nfor i in (1,2) do\nshow a.[i].png # note\nend do\n}\n",
		"group G{\nshow a1.png # note\nshow a2.png # note\n}\n");
	Same("for i in (1,2) do\nshow a.[i].png & text \"b\"\nend do\n",
		"show a1.png & text \"b\"\nshow a2.png & text \"b\"\n");
	Same("for i in (1,2) do\nuse F.[i].ttf\ntext \"b\"\nend do\n",
		"use F1.ttf\ntext \"b\"\nuse F2.ttf\ntext \"b\"\n");
}

TEST_CASE("for: rows keep the number of the line they were written on"){
	const Scene s = ParseScene("[Commands]\nfor i in (1,2) do\nshow a.[i].png\nend do\nclear\n");
	REQUIRE(s.commands.size() == 3);
	CHECK(s.commands[0].lineNumber == 3);
	CHECK(s.commands[1].lineNumber == 3);
	CHECK(s.commands[2].lineNumber == 5);
	REQUIRE(s.sourceLines.size() == 5);
	CHECK(s.sourceLines[2] == "show a.[i].png");
}

TEST_CASE("for: CR LF, and cue notes"){
	const Scene s = ParseScene("[Cue]\r\nGo  now\r\n[Commands]\r\nfor i in (1,2) do\r\nshow a.[i].png \\Go\r\nend do\r\n");
	REQUIRE(s.commands.size() == 2);
	CHECK(s.commands[1].argument == "a2.png");
	CHECK(s.commands[1].cueName == "Go");
}

TEST_CASE("for: mistakes are warned about and never eat the rest of the scene"){
	struct Case{ const char* what; std::string block; int line; std::string msg; };
	const Case cases[] = {
		{"zero step", "for i in (1,3,0) do\nclear\nend do\n", 2, "step can't be 0"},
		{"wrong direction", "for i in (1,3,-1) do\nclear\nend do\n", 2, "never runs"},
		{"no do", "for i in (1,3)\nclear\nend do\n", 2, "expected 'for"},
		{"no brackets", "for i in 1,3 do\nclear\nend do\n", 2, "expected 'for"},
		{"not a number", "for i in (1,x) do\nclear\nend do\n", 2, "not a whole number"},
		{"huge number", "for i in (1,99999999999999999999) do\nclear\nend do\n", 2, "not a whole number"},
		{"same index", "for i in (1,1) do\nfor i in (1,2) do\nclear\nend do\nend do\n", 3, "already uses"},
		{"stray end do", "end do\n", 2, "without a 'for'"},
		{"stray end if", "end if\n", 2, "without an 'if'"},
		{"stray break", "break\n", 2, "outside a 'for'"},
		{"bad if", "for i in (1,1) do\nif i = 1 do\nclear\nend if\nend do\n", 3, "expected 'if"},
		{"unknown name in if", "for i in (1,1) do\nif j == 1 do\nclear\nend if\nend do\n", 3, "'j' is not"},
		{"unknown index", "for i in (1,1) do\ntext \".[j].\"\nend do\n", 3, "not the index"},
		{"no end if", "for i in (1,1) do\nif i == 1 do\nclear\nend do\n", 3, "no 'end if'"},
		{"no end do", "for i in (1,3) do\nclear\n", 2, "no 'end do'"},
	};
	for(const auto& c : cases){
		CAPTURE(c.what);
		const Scene s = ParseScene("[Commands]\n" + c.block + "text \"last\"\n");
		CHECK(Warns(s, c.line, c.msg));
		REQUIRE_FALSE(s.commands.empty());
		CHECK(s.commands.back().argument == "last");
	}
}

TEST_CASE("for: a missing end do stops at the section"){
	const Scene s = ParseScene("[Macro]\nM{\nfor i in (1,2) do\nclear\n}\n[Commands]\ntext \"a\"\n");
	REQUIRE(s.commands.size() == 1);
	CHECK(s.commands[0].argument == "a");
}

TEST_CASE("for: a runaway loop is cut off, the rest of the scene is kept"){
	for(const char* head : {"for i in (1,999999999) do\nclear\nend do\n",
	                        "for i in (1,999999999) do\nend do\n",
	                        "for a in (1,9999) do\nfor b in (1,9999) do\nclear\nend do\nend do\n"}){
		const Scene s = ParseScene(std::string("[Commands]\n") + head + "text \"last\"\n");
		CHECK(s.commands.size() <= (size_t)ForLoop::MAX_LINES + 1);
		REQUIRE_FALSE(s.commands.empty());
		CHECK(s.commands.back().argument == "last");
		CHECK(s.warnings.size() == 1);
	}
}

TEST_CASE("Lines that only start with for / if are what they were"){
	for(const char* line : {"for sjov", "if you like", "form", "iffy", "breaking news"}){
		CAPTURE(line);
		const Scene s = ParseScene(std::string("[Commands]\n") + line + "\nclear\n");
		REQUIRE(s.commands.size() == 2);
		CHECK(s.commands[0].type == CommandType::Text);
	}
	// Outside a loop, `.[i].` is ordinary text.
	const Scene s = ParseScene("[Commands]\ntext \"a.[i].b\"\n");
	REQUIRE(s.commands.size() == 1);
	CHECK(s.commands[0].argument == "a.[i].b");
	// The `for` key of an animation is not a loop.
	const Scene a = ParseScene("[Animation]\nM{\nshow = a.png\npath = [0,0], [1,1]\nduration = 100\nfor = 3\n}\n[Commands]\nshow M\n");
	REQUIRE(a.animations.size() == 1);
	CHECK(a.animations[0].forSec == doctest::Approx(3.0f));
}

TEST_CASE("Macros: block forms in the body"){
	auto same = [](const std::string& macro, const std::string& call, const std::string& byHand){
		CHECK(DumpOf("[Macro]\n" + macro + "[Commands]\n" + call + "text \"after\"\n")
			== DumpOf("[Commands]\n" + byHand + "text \"after\"\n"));
	};
	same("M{\nrun{\nshow a.png\ntext \"x\"\n}\nclear\n}\n", "macro M\n", "run{\nshow a.png\ntext \"x\"\n}\nclear\n");
	same("M\n{\nrun\n{\nshow a.png\n}\n}\n", "macro M\n", "run{\nshow a.png\n}\n");
	same("M{\nloop(2){\nshow a.png\n}\nclear\n}\n", "macro M\n", "loop(2){\nshow a.png\n}\nclear\n");
	same("M{\nloop(2)\n{\nshow a.png\n}\nclear\n}\n", "macro M\n", "loop(2){\nshow a.png\n}\nclear\n");
	same("M{\ngroup G{\nshow a.png\n}\nclear G\n}\n", "macro M\n", "group G{\nshow a.png\n}\nclear G\n");
	same("M{\nfor i in (1,2) do\nshow a.[i].png\nend do\n}\n", "macro M\n", "show a1.png\nshow a2.png\n");
	// A macro in a macro, whichever is defined first.
	same("A{\nmacro B\nclear\n}\nB{\nshow b.png\n}\n", "macro A\n", "show b.png\nclear\n");
	// A macro inside a block.
	same("M{\nshow a.png\ntext \"x\"\n}\n", "run{\nmacro M\n}\n", "run{\nshow a.png\ntext \"x\"\n}\n");
	same("M{\nshow a.png\n}\n", "loop(2){\nmacro M\n}\n", "loop(2){\nshow a.png\n}\n");
	same("M{\nshow a.png\n}\n", "for i in (1,2) do\nmacro M\nend do\n", "show a.png\nshow a.png\n");
	same("M{\nrun{\nshow a.png\n}\n}\n", "group G{\nmacro M\n}\n", "group G{\nrun{\nshow a.png\n}\n}\n");
	// The macro after one with a block in it is still found.
	same("A{\nrun{\nclear\n}\n}\nB{\nshow b.png\n}\n", "macro B\n", "show b.png\n");
}

TEST_CASE("Macros: one that uses itself is left out with a warning"){
	const Scene s = ParseScene("[Macro]\nA{\nclear\nmacro B\n}\nB{\nmacro A\n}\n[Commands]\nmacro A\ntext \"x\"\n");
	REQUIRE(s.commands.size() == 2);
	CHECK(Warns(s, 7, "uses itself"));
}

TEST_CASE("Project scanner: pictures a loop names that don't exist"){
	TempDir tmp("forscan");
	tmp.Write("schema.toml", "[Structure]\nakter = 1\n[Structure.Akt1]\nschema = [\"S\"]\n");
	tmp.Write("pictures/p1.png", "x");
	tmp.Write("pictures/p2.png", "x");
	tmp.Write("scenes/S.ngk", "[Commands]\nfor i in (1,3) do\nshow p.[i].png\nend do\nfor j in (1,2,0) do\nend do\n");
	const auto r = ProjectScanner::Scan(tmp.Str());
	int missing = 0, step = 0;
	for(const auto& f : r.findings){
		if(f.message.find("not found") != std::string::npos){
			missing++;
			CHECK(f.line == 3);
			CHECK(f.message.find("p3.png") != std::string::npos);
		}
		if(f.message.find("step can't be 0") != std::string::npos && f.line == 5) step++;
	}
	CHECK(missing == 1);
	CHECK(step == 1);
}
