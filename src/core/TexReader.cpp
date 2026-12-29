#include "core/TexReader.hpp"
#include "core/Logger.hpp"
#include "core/Platform.hpp"
#include "core/TexParser.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <locale>
#include <map>
#include <set>
#include <sstream>

namespace SatyrAV{

namespace fs = std::filesystem;

namespace{

using Line = TexDocument::Line;

std::string Trim(const std::string& s){
	size_t a = 0, b = s.size();
	while(a < b && std::isspace((unsigned char)s[a])) a++;
	while(b > a && std::isspace((unsigned char)s[b - 1])) b--;
	return s.substr(a, b - a);
}

// ASCII, plus ÆØÅ.
std::string Lower(const std::string& s){
	std::string o;
	for(size_t i = 0; i < s.size(); i++){
		const unsigned char c = (unsigned char)s[i];
		if(c == 0xC3 && i + 1 < s.size()){
			unsigned char d = (unsigned char)s[++i];
			if(d >= 0x80 && d <= 0x9E && d != 0x97) d += 0x20;
			o += (char)c; o += (char)d;
		} else o += (char)std::tolower(c);
	}
	return o;
}

void ReplaceAll(std::string& s, const std::string& a, const std::string& b){
	for(size_t i = 0; (i = s.find(a, i)) != std::string::npos; i += b.size())
		s.replace(i, a.size(), b);
}

// Runs of white space, line breaks included, to one space.
std::string OneLine(const std::string& s){
	std::string o;
	for(char c : s){
		if(std::isspace((unsigned char)c)){
			if(!o.empty() && o.back() != ' ') o += ' ';
		} else o += c;
	}
	return Trim(o);
}

bool IsUtf8(const std::string& s){
	for(size_t i = 0; i < s.size(); ){
		const unsigned char c = (unsigned char)s[i];
		const int n = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1
			: c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
		if(n < 0 || i + n >= s.size() + (n == 0 ? 1 : 0)) return false;
		for(int k = 1; k <= n; k++)
			if(((unsigned char)s[i + k] & 0xC0) != 0x80) return false;
		i += n + 1;
	}
	return true;
}

// UTF-8, LF line ends, comments gone. A comment would take its line break
// with it, as in TeX, and join two lyric lines; here the break stays, and a
// line that is only a comment disappears.
std::string Prepare(std::string s){
	if(s.rfind("\xEF\xBB\xBF", 0) == 0) s.erase(0, 3);
	if(!IsUtf8(s)){ // an old manuscript in Latin-1
		std::string u;
		for(char ch : s){
			const unsigned char c = (unsigned char)ch;
			if(c < 0x80) u += ch;
			else{ u += (char)(0xC0 | (c >> 6)); u += (char)(0x80 | (c & 0x3F)); }
		}
		s = u;
	}
	std::string out, line;
	std::istringstream in(s);
	while(std::getline(in, line)){
		if(!line.empty() && line.back() == '\r') line.pop_back();
		size_t cut = std::string::npos;
		for(size_t i = 0; i < line.size(); i++){
			if(line[i] == '\\'){ i++; continue; }
			if(line[i] == '%'){ cut = i; break; }
		}
		if(cut != std::string::npos){
			line = line.substr(0, cut);
			if(Trim(line).empty()) continue;
		}
		out += line + "\n";
	}
	return out;
}

// ── Plain text of a piece of the tree ────────────────────────

const char* Symbol(const std::string& name){
	static const std::map<std::string, const char*> m = {
		{"ae", "æ"}, {"AE", "Æ"}, {"o", "ø"}, {"O", "Ø"}, {"aa", "å"}, {"AA", "Å"},
		{"ss", "ß"}, {"dots", "…"}, {"ldots", "…"}, {"textellipsis", "…"},
		{"textbackslash", "/"}, {"quad", " "}, {"qquad", " "}, {"par", "\n"},
		{"newline", "\n"}, {",", " "}, {";", " "}, {"!", ""}, {"-", ""}, {"/", ""}};
	auto it = m.find(name);
	return it == m.end() ? nullptr : it->second;
}

std::string Plain(const std::vector<TexNode>& nodes);

// "" for what is for the cast: \act{...} and the like.
std::string PlainNode(const TexNode& n){
	switch(n.kind){
		case TexNodeKind::Text: return n.text;
		case TexNodeKind::Math: return n.text;
		case TexNodeKind::Group: return Plain(n.children);
		case TexNodeKind::Environment: return n.text + Plain(n.children);
		case TexNodeKind::Command: break;
	}
	if(n.name == "act" || n.name == "does" || n.name == "scene" || n.name == "label") return "";
	if(n.name == "\\") return "\n";
	if(n.name == "\n") return "\n";
	std::string out;
	if(const char* sym = Symbol(n.name)) out = sym;
	else if(n.name.size() == 1 && std::string("%{}$&#_ ").find(n.name[0]) != std::string::npos)
		return n.name;
	for(const auto& a : n.args) out += Plain(a);
	return out;
}

std::string Plain(const std::vector<TexNode>& nodes){
	std::string out;
	for(const auto& n : nodes) out += PlainNode(n);
	return out;
}

// TeX's ways of writing punctuation.
std::string Typeset(std::string s){
	ReplaceAll(s, "``", "“");
	ReplaceAll(s, "''", "”");
	ReplaceAll(s, "---", "—");
	ReplaceAll(s, "--", "–");
	ReplaceAll(s, "~", " ");
	return s;
}

std::string Text(const std::vector<TexNode>& nodes){
	return OneLine(Typeset(Plain(nodes)));
}

// ── Songs ────────────────────────────────────────────────────

// How the line's brackets go on from `depth`; `outside` is set when there
// is text outside them.
int Brackets(const std::string& s, int depth, bool& outside){
	for(char c : s){
		if(c == '(') depth++;
		else if(c == ')'){ if(depth > 0) depth--; }
		else if(depth == 0 && !std::isspace((unsigned char)c)) outside = true;
	}
	return depth;
}

// A bracket longer than this is a stage direction, not an echo.
constexpr size_t LONG_BRACKET = 60;

// One \sings block's source text to lines. Text that is all in brackets,
// possibly over several lines, is a stage direction when it is long or is
// the whole block; a short one ("(bomb, bomb, bomb)") is sung.
std::vector<Line> BlockLines(const std::string& raw){
	std::vector<std::string> lines;
	std::string l;
	std::istringstream in(raw);
	while(std::getline(in, l)) lines.push_back(OneLine(Typeset(l)));

	std::vector<Line> out;
	for(size_t i = 0; i < lines.size(); i++){
		if(lines[i].empty()) continue;
		if(lines[i][0] == '\x01'){ // \scene, see Collect
			out.push_back({lines[i].substr(1), true});
			continue;
		}
		if(lines[i][0] == '('){
			std::string joined;
			bool outside = false;
			int depth = 0;
			size_t k = i;
			for(; k < lines.size() && !lines[k].empty() && lines[k][0] != '\x01'; k++){
				joined += (joined.empty() ? "" : " ") + lines[k];
				depth = Brackets(lines[k], depth, outside);
				if(depth == 0 || outside) break;
			}
			if(depth == 0 && !outside && joined.size() > LONG_BRACKET){
				out.push_back({joined, true});
				i = k;
				continue;
			}
		}
		out.push_back({lines[i], false});
	}
	auto allBrackets = [](const Line& x){
		bool outside = false;
		return x.direction || (x.text[0] == '(' && Brackets(x.text, 0, outside) == 0 && !outside);
	};
	if(std::all_of(out.begin(), out.end(), allBrackets))
		for(auto& x : out) x.direction = true;
	return out;
}

void Collect(const std::vector<TexNode>& nodes, std::vector<std::string>& blocks){
	for(const auto& n : nodes){
		if(n.kind == TexNodeKind::Command && n.name == "sings"){
			blocks.emplace_back();
		} else if(n.kind == TexNodeKind::Command && n.name == "scene"){
			// Marked, so that BlockLines knows it.
			const std::string t = n.args.empty() ? "" : Text(n.args[0]);
			if(!t.empty()) blocks.back() += "\n\x01" + t + "\n";
		} else if(n.kind == TexNodeKind::Group || n.kind == TexNodeKind::Environment){
			Collect(n.children, blocks);
		} else{
			blocks.back() += PlainNode(n);
		}
	}
}

// ── Roles ────────────────────────────────────────────────────

void AddOnce(std::vector<std::string>& list, const std::string& name){
	if(std::find(list.begin(), list.end(), name) == list.end()) list.push_back(name);
}

// \role{S1}[Actor] What the role is. Instructors are not on stage, and a
// ninja has a list of its own.
void ReadRoles(const std::vector<TexNode>& nodes, TexDocument& doc){
	for(size_t i = 0; i < nodes.size(); i++){
		const TexNode& n = nodes[i];
		if(n.kind != TexNodeKind::Command || n.name != "role") continue;
		const std::string actor = n.optArgs.empty() ? "" : Text(n.optArgs[0]);
		if(actor.empty()) continue;
		std::vector<TexNode> rest;
		for(size_t k = i + 1; k < nodes.size() && !(nodes[k].kind == TexNodeKind::Command
			&& nodes[k].name == "role"); k++) rest.push_back(nodes[k]);
		const std::string what = Lower(Text(rest));
		if(what.rfind("instrukt", 0) == 0 || what.rfind("instruct", 0) == 0) continue;
		AddOnce(what.rfind("ninja", 0) == 0 ? doc.ninjas : doc.actors, actor);
	}
}

void Walk(const std::vector<TexNode>& nodes, TexDocument& doc){
	for(const auto& n : nodes){
		if(n.kind == TexNodeKind::Command && !n.args.empty()){
			if(n.name == "title") doc.title = Text(n.args[0]);
			else if(n.name == "eta"){
				const std::string eta = Text(n.args[0]);
				doc.etaSeconds = TexReader::ParseEta(eta);
				if(doc.etaSeconds < 0)
					doc.problems.push_back("the time '" + eta + "' was not understood");
			}
		} else if(n.kind == TexNodeKind::Environment){
			if(n.name == "roles"){
				ReadRoles(n.children, doc);
			} else if(n.name == "song"){
				doc.hasSong = true;
				std::vector<std::string> raw(1);
				Collect(n.children, raw);
				for(const auto& r : raw){
					auto lines = BlockLines(r);
					if(!lines.empty()) doc.blocks.push_back(std::move(lines));
				}
			} else{
				if(n.name == "sketch") doc.hasSketch = true;
				Walk(n.children, doc);
			}
		} else if(n.kind == TexNodeKind::Group){
			Walk(n.children, doc);
		}
	}
}

// ── Writing ──────────────────────────────────────────────────

// The backstage screen splits on `;`.
std::string BackstageText(std::string s){
	ReplaceAll(s, ";", ",");
	ReplaceAll(s, "\"", "'");
	return s;
}

std::string List(const std::vector<std::string>& names){
	if(names.empty()) return "[\"\"]";
	std::string o;
	for(const auto& n : names) o += (o.empty() ? "[\"" : ", \"") + BackstageText(n) + "\"";
	return o + "]";
}

bool ReadFile(const fs::path& p, std::string& out){
	std::ifstream in(p, std::ios::binary);
	if(!in) return false;
	std::stringstream ss;
	ss << in.rdbuf();
	out = ss.str();
	return !in.bad();
}

// `<stem>_YYYY-MM-DD` or `<stem>_YYYY-MM-DD-N`
bool IsDatedCopy(const std::string& name, const std::string& stem){
	if(name.rfind(stem + "_", 0) != 0) return false;
	const std::string d = name.substr(stem.size() + 1);
	if(d.size() < 10) return false;
	for(size_t i = 0; i < d.size(); i++){
		if(i == 4 || i == 7 || i == 10){ if(d[i] != '-') return false; }
		else if(!std::isdigit((unsigned char)d[i])) return false;
	}
	return d.size() != 11;
}

constexpr const char* NO_TITLE = "No title found";

} // namespace

namespace TexReader{

int ParseEta(const std::string& text){
	std::string s = Lower(text);
	for(const char* drop : {"$", "\\", "{", "}", "~", "(", ")"}) ReplaceAll(s, drop, " ");
	ReplaceAll(s, "½", ".5");
	ReplaceAll(s, "–", "-");
	ReplaceAll(s, "--", "-");
	static const std::map<std::string, double> words = {
		{"et", 1}, {"ét", 1}, {"en", 1}, {"én", 1}, {"one", 1}, {"a", 1}, {"to", 2}, {"two", 2},
		{"tre", 3}, {"three", 3}, {"fire", 4}, {"four", 4}, {"fem", 5}, {"five", 5},
		{"seks", 6}, {"six", 6}, {"syv", 7}, {"seven", 7}, {"otte", 8}, {"eight", 8},
		{"ni", 9}, {"nine", 9}, {"ti", 10}, {"ten", 10}, {"halvanden", 1.5},
		{"halvandet", 1.5}, {"halv", 0.5}, {"halvt", 0.5}, {"half", 0.5}};

	// Numbers, words and the signs that matter, one token each.
	struct Tok{ char kind; double num; std::string word; }; // n, w, or the sign
	std::vector<Tok> toks;
	for(size_t i = 0; i < s.size(); ){
		const unsigned char c = (unsigned char)s[i];
		if(std::isdigit(c) || ((c == '.' || c == ',') && i + 1 < s.size()
			&& std::isdigit((unsigned char)s[i + 1]))){
			std::string num;
			bool point = false;
			while(i < s.size()){
				if(std::isdigit((unsigned char)s[i])) num += s[i++];
				else if(!point && (s[i] == '.' || s[i] == ',') && i + 1 < s.size()
					&& std::isdigit((unsigned char)s[i + 1])){ num += '.'; point = true; i++; }
				else break;
			}
			if(num.size() > 8) return -1;
			// Not std::stod: it follows the system's decimal comma.
			std::istringstream in(num[0] == '.' ? "0" + num : num);
			in.imbue(std::locale::classic());
			double v = 0;
			in >> v;
			toks.push_back({'n', v, ""});
		} else if(std::isalpha(c) || c >= 0x80){
			std::string w;
			while(i < s.size() && (std::isalpha((unsigned char)s[i]) || (unsigned char)s[i] >= 0x80)) w += s[i++];
			auto it = words.find(w);
			if(it != words.end()) toks.push_back({'n', it->second, w});
			else toks.push_back({'w', 0, w});
		} else{
			if(c == ':' || c == '-' || c == '/') toks.push_back({(char)c, 0, ""});
			i++;
		}
	}

	auto unit = [](const std::string& w) -> double {
		if(w == "m" || w.rfind("min", 0) == 0) return 60;
		if(w == "s" || w.rfind("sek", 0) == 0 || w.rfind("sec", 0) == 0) return 1;
		if(w == "h" || w == "t" || w.rfind("time", 0) == 0 || w.rfind("hour", 0) == 0) return 3600;
		return 0;
	};
	auto isSign = [&](size_t i, char k){ return i < toks.size() && toks[i].kind == k; };

	double total = 0, lastUnit = 0;
	bool any = false;
	for(size_t i = 0; i < toks.size(); ){
		if(toks[i].kind == 'w'){
			// "ca.", "og", "cirka" pass; a unit with no number ("$n$
			// minutter") means nobody knows.
			if(unit(toks[i].word) > 0) return -1;
			i++;
			continue;
		}
		if(toks[i].kind != 'n'){ i++; continue; }
		double v = toks[i].num;
		const bool word = !toks[i].word.empty();
		i++;
		if(isSign(i, ':') && isSign(i + 1, 'n')){                    // 2:30
			v = v * 60 + toks[i + 1].num;
			i += 2;
			if(isSign(i, ':') && isSign(i + 1, 'n')){ v = v * 60 + toks[i + 1].num; i += 2; }
			while(i < toks.size() && toks[i].kind == 'w' && unit(toks[i].word) > 0) i++;
			total += v;
			any = true;
			continue;
		}
		if(isSign(i, '/') && isSign(i + 1, 'n') && toks[i + 1].num > 0){ // 1/2
			v /= toks[i + 1].num;
			i += 2;
		} else if(isSign(i, 'n') && isSign(i + 1, '/') && isSign(i + 2, 'n')
			&& toks[i + 2].num > 0){                                  // 2 1/2
			v += toks[i].num / toks[i + 2].num;
			i += 3;
		} else if(word && isSign(i, 'n') && !toks[i].word.empty()){   // "et halvt"
			v *= toks[i].num;
			i++;
		}
		// "3-4 minutter", "3 til 4 min": the longer one.
		if((isSign(i, '-') || (isSign(i, 'w') && (toks[i].word == "til" || toks[i].word == "eller")))
			&& isSign(i + 1, 'n')){
			v = std::max(v, toks[i + 1].num);
			i += 2;
		}
		double u = isSign(i, 'w') ? unit(toks[i].word) : 0;
		if(u > 0) i++;
		else if(word && !any) return -1;                              // "en lang en"
		else if(word) continue;
		else u = lastUnit == 60 ? 1 : lastUnit == 3600 ? 60 : 60;     // "2m30", or just "4"
		total += v * u;
		lastUnit = u;
		any = true;
	}
	const long sec = std::lround(total);
	return any && sec > 0 && sec < 24 * 3600 ? (int)sec : -1;
}

TexDocument Read(const std::string& source){
	TexDocument doc;
	TexParser parser;
	const auto tree = parser.Parse(Prepare(source));
	Walk(tree, doc);
	if(doc.title.empty()) doc.problems.push_back("no title");
	if(doc.etaSeconds < 0 && std::none_of(doc.problems.begin(), doc.problems.end(),
		[](const std::string& p){ return p.rfind("the time", 0) == 0; }))
		doc.problems.push_back("no time (\\eta)");
	if(doc.actors.empty()) doc.problems.push_back("no actors");
	if(!doc.hasSong && !doc.hasSketch)
		doc.problems.push_back("neither a song nor a sketch was found");
	if(doc.hasSong && doc.blocks.empty())
		doc.problems.push_back("the song has no lines");
	return doc;
}

std::string ToNgk(const TexDocument& doc){
	// A `#` would start a comment.
	std::string name = BackstageText(doc.title.empty() ? NO_TITLE : doc.title);
	if(name.find('#') != std::string::npos) name = "\"" + name + "\"";
	// 69 minutes: nobody will think it is real.
	const int sec = doc.etaSeconds < 0 ? 69 * 60 : doc.etaSeconds;

	std::string o = "[Options]\nbc = black\n\n[Backstage]\n";
	o += "Name         = " + name + "\n";
	o += "ExpectedTime = " + std::to_string(sec / 60) + "m" + std::to_string(sec % 60) + "s\n";
	o += "Actors       = " + List(doc.actors) + "\n";
	o += "Ninjas       = " + List(doc.ninjas) + "\n";
	o += "\n[Commands]\n";

	// Lines on the slave now: cleared before a new block, and before a third
	// line within one.
	int onScreen = 0;
	bool shown = false;
	for(const auto& block : doc.blocks){
		const bool sung = std::any_of(block.begin(), block.end(),
			[](const Line& l){ return !l.direction; });
		if(sung && onScreen > 0){ o += "clearText\n"; onScreen = 0; }
		for(const auto& l : block){
			if(l.direction){ o += "# " + l.text + "\n"; continue; }
			if(onScreen == TexReader::MAX_LINES_ON_SCREEN){ o += "clearText\n"; onScreen = 0; }
			onScreen++;
			std::string t = l.text;
			ReplaceAll(t, "\"", "”"); // would end the string
			o += "text \"" + t + "\"\n";
		}
		shown = shown || sung;
		o += "\n";
	}
	if(shown) o += "# End of song\nclearText\n";
	return o;
}

std::string SafeFileName(const std::string& title){
	std::string o;
	for(char c : title){
		if((unsigned char)c < 0x20 || std::string("<>:\"/\\|?*").find(c) != std::string::npos) continue;
		o += c;
	}
	// No spaces at all: `Bomber på Cafeen` is BomberpåCafeen.
	o.erase(std::remove_if(o.begin(), o.end(),
		[](unsigned char c){ return std::isspace(c); }), o.end());
	while(!o.empty() && o.back() == '.') o.pop_back();
	// Windows' device names can't be files.
	static const std::set<std::string> devices = {"con", "prn", "aux", "nul"};
	const std::string low = Lower(o);
	if(devices.count(low) || (low.size() == 4 && (low.rfind("com", 0) == 0 || low.rfind("lpt", 0) == 0)
		&& std::isdigit((unsigned char)low[3]))) o += "_";
	return o.empty() ? SafeFileName(NO_TITLE) : o;
}

TexImportReport ImportProject(const std::string& projectPath, const std::string& date){
	TexImportReport report;
	std::error_code ec;
	const fs::path dir = Platform::Utf8ToPath(projectPath + "/texfiles");
	if(!fs::is_directory(dir, ec)){
		report.folderFound = false;
		return report;
	}
	std::vector<fs::path> paths;
	for(fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)){
		std::error_code fileEc;
		if(it->is_regular_file(fileEc) && Lower(it->path().extension().u8string()) == ".tex")
			paths.push_back(it->path());
	}
	std::sort(paths.begin(), paths.end());

	struct Item{ fs::path path; TexDocument doc; std::string stem; bool ok = false; };
	std::vector<Item> items;
	std::map<std::string, int> titles;
	for(const auto& p : paths){
		Item item;
		item.path = p;
		std::string source;
		item.ok = ReadFile(p, source);
		if(item.ok){
			item.doc = Read(source);
			item.stem = SafeFileName(item.doc.title.empty() ? NO_TITLE : item.doc.title);
			titles[Lower(item.stem)]++;
		}
		items.push_back(std::move(item));
	}

	const std::string scenes = projectPath + "/scenes";
	Platform::EnsureDirectoryExists(scenes);
	for(auto& item : items){
		TexImportFile f;
		f.tex = item.path.filename().u8string();
		f.problems = item.doc.problems;
		if(!item.ok) f.problems.push_back("could not be read");
		else{
			// The title decides the name, even when two manuscripts share
			// one by mistake: the second then gets a date like any existing
			// scene, and the log says why.
			if(titles[Lower(item.stem)] > 1){
				f.problems.push_back("another .tex file has the same title, '"
					+ item.doc.title + "'");
			}
			const std::string text = ToNgk(item.doc);

			// Already there, word for word?
			bool same = false;
			for(fs::directory_iterator it(Platform::Utf8ToPath(scenes), ec), end;
			    !ec && it != end && !same; it.increment(ec)){
				if(it->path().extension() != ".ngk") continue;
				const std::string have = it->path().stem().u8string();
				std::string old;
				if((have == item.stem || IsDatedCopy(have, item.stem))
					&& ReadFile(it->path(), old) && old == text){
					same = true;
					f.ngk = have + ".ngk";
				}
			}
			if(same) f.result = TexImportFile::Result::Unchanged;
			else{
				auto path = [&](const std::string& n){ return Platform::Utf8ToPath(scenes + "/" + n + ".ngk"); };
				std::string name = item.stem;
				if(fs::exists(path(name), ec)) name = item.stem + "_" + date;
				for(int n = 2; fs::exists(path(name), ec); n++)
					name = item.stem + "_" + date + "-" + std::to_string(n);
				f.ngk = name + ".ngk";
				std::ofstream out(path(name), std::ios::binary);
				out << text;
				out.close();
				if(out) f.result = TexImportFile::Result::Written;
				else f.problems.push_back("scenes/" + f.ngk + " could not be written");
			}
		}

		const char* what = "failed";
		switch(f.result){
			case TexImportFile::Result::Written:   report.written++;   what = "written"; break;
			case TexImportFile::Result::Unchanged: report.unchanged++; what = "unchanged"; break;
			case TexImportFile::Result::Failed:    report.failed++;    break;
		}
		Logger::Instance().Infof("TeX import: %s -> %s: %s", f.tex.c_str(),
			f.ngk.empty() ? "-" : f.ngk.c_str(), what);
		for(const auto& p : f.problems)
			Logger::Instance().Warnf("TeX import: %s: %s", f.tex.c_str(), p.c_str());
		report.files.push_back(std::move(f));
	}
	return report;
}

TexImportReport ImportProject(const std::string& projectPath){
	const std::time_t now = std::time(nullptr);
	std::tm local{};
#ifdef _WIN32
	localtime_s(&local, &now);
#else
	localtime_r(&now, &local);
#endif
	char buf[16];
	std::strftime(buf, sizeof(buf), "%Y-%m-%d", &local);
	return ImportProject(projectPath, buf);
}

} // namespace TexReader

} // namespace SatyrAV
