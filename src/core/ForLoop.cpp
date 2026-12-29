#include "core/ForLoop.hpp"
#include "core/SceneParser.hpp"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <memory>
#include <set>

namespace SatyrAV{

namespace{

std::string Trim(const std::string& s){
	size_t a = 0, b = s.size();
	while(a < b && std::isspace((unsigned char)s[a])) a++;
	while(b > a && std::isspace((unsigned char)s[b - 1])) b--;
	return s.substr(a, b - a);
}

// The line without its comment, trimmed.
std::string Bare(const std::string& raw){
	const size_t cp = FindCommentStart(raw);
	return Trim(cp == std::string::npos ? raw : raw.substr(0, cp));
}

// Index names: letters (æøå included), digits and `_`.
bool IsNameChar(char c){
	const unsigned char u = (unsigned char)c;
	return std::isalnum(u) || c == '_' || u >= 0x80;
}

bool IsName(const std::string& s){
	if(s.empty() || std::isdigit((unsigned char)s[0])) return false;
	return std::all_of(s.begin(), s.end(), IsNameChar);
}

std::vector<std::string> Words(const std::string& s){
	std::vector<std::string> out;
	std::string w;
	for(char c : s){
		if(std::isspace((unsigned char)c)){
			if(!w.empty()){ out.push_back(w); w.clear(); }
		} else w += c;
	}
	if(!w.empty()) out.push_back(w);
	return out;
}

// `keyword` as the first word. `for(` and `if(` count too, so that a
// missing space is reported as a bad header.
bool StartsWith(const std::string& line, const char* keyword){
	const std::string k(keyword);
	if(line.compare(0, k.size(), k) != 0) return false;
	return line.size() == k.size() || std::isspace((unsigned char)line[k.size()])
		|| line[k.size()] == '(';
}

bool IsEnd(const std::string& line, const char* what){
	const auto w = Words(line);
	return w.size() == 2 && w[0] == "end" && w[1] == what;
}

// Takes the trailing word `do` off; false if it isn't there.
bool TakeDo(std::string& s){
	s = Trim(s);
	if(s.size() < 3 || s.compare(s.size() - 2, 2, "do") != 0) return false;
	const char before = s[s.size() - 3];
	if(!std::isspace((unsigned char)before) && before != ')') return false;
	s = Trim(s.substr(0, s.size() - 2));
	return true;
}

// A line opens a block only when it looks like one. Any other line starting
// with these words stays what it was before 2.2.0 (text, with a warning).
bool IsForLine(const std::string& line){
	if(!StartsWith(line, "for")) return false;
	std::string s = line;
	const auto w = Words(line);
	return TakeDo(s) || (w.size() >= 3 && w[2] == "in");
}

bool IsIfLine(const std::string& line){
	if(!StartsWith(line, "if")) return false;
	std::string s = line;
	return TakeDo(s) || s.find_first_of("<>=") != std::string::npos;
}

bool ParseInt(const std::string& text, int64_t& out){
	const std::string t = Trim(text);
	size_t i = (!t.empty() && (t[0] == '-' || t[0] == '+')) ? 1 : 0;
	if(i == t.size() || t.size() - i > 9) return false; // 9 digits: no overflow
	for(size_t k = i; k < t.size(); k++)
		if(!std::isdigit((unsigned char)t[k])) return false;
	out = std::stoll(t);
	return true;
}

// ── Blocks ───────────────────────────────────────────────────

struct Node{
	enum class Kind{ Line, For, If, Break };
	Kind kind = Kind::Line;
	SourceLine line;              // for a block: its header
	bool closed = true;
	std::vector<Node> children;
};

struct ForHeader{
	std::string name;
	int64_t from = 0, to = 0, step = 1;
};

using Indexes = std::vector<std::pair<std::string, int64_t>>;

const int64_t* Find(const Indexes& idx, const std::string& name){
	for(const auto& p : idx) if(p.first == name) return &p.second;
	return nullptr;
}

// Is `rest` a file extension and nothing more: `png`, `png 0, 500`, `png)`?
bool IsExtension(const std::string& rest){
	static const std::set<std::string> known = {
		"png", "jpg", "jpeg", "gif", "bmp", "webp", "svg", "tif", "tiff", "avif",
		"mp4", "avi", "mkv", "webm", "mov", "m4v",
		"mp3", "wav", "ogg", "flac", "m4a", "aac", "opus",
		"ttf", "otf", "ttc"};
	std::string ext;
	size_t i = 0;
	while(i < rest.size() && std::isalnum((unsigned char)rest[i])){
		ext += (char)std::tolower((unsigned char)rest[i]);
		i++;
	}
	if(!known.count(ext)) return false;
	// `.[i].png.bak` or `.[i].png_2`: part of a longer name.
	return i == rest.size() || (rest[i] != '.' && !IsNameChar(rest[i]) && rest[i] != '-');
}

// Replaces each `.[name].` with its value. The two dots belong to the
// notation (`pic.[i].ture.png` is pic4ture.png), except the second one when
// what follows is a file extension: `picture.[i].png` is picture4.png.
// Two in a row may share a dot: `.[a].[b].`.
std::string Substitute(const std::string& s, const Indexes& idx){
	if(idx.empty()) return s;
	std::string out;
	size_t i = 0;
	bool shared = false;          // the dot before s[i] was just used up
	while(i < s.size()){
		size_t open = std::string::npos;
		if(shared && s[i] == '[') open = i;
		else if(s[i] == '.' && i + 1 < s.size() && s[i + 1] == '[') open = i + 1;
		if(open != std::string::npos){
			const size_t close = s.find(']', open);
			if(close != std::string::npos && close + 1 < s.size() && s[close + 1] == '.'){
				const int64_t* v = Find(idx, s.substr(open + 1, close - open - 1));
				if(v){
					out += std::to_string(*v);
					i = close + 2;
					if(IsExtension(s.substr(i))) out += '.';
					shared = true;
					continue;
				}
			}
		}
		out += s[i++];
		shared = false;
	}
	return out;
}

class Expander{
public:
	Expander(std::vector<Scene::Warning>& w) : warnings(w){}
	std::vector<SourceLine> out;

	// One section's lines.
	void Section(const std::vector<SourceLine>& lines){
		src = &lines;
		pos = 0;
		std::vector<Node::Kind> open;
		std::vector<Node> tree;
		while(pos < lines.size()) Parse(tree, open);
		Indexes idx;
		Emit(tree, idx, false);
	}

private:
	std::vector<Scene::Warning>& warnings;
	std::set<std::pair<int, std::string>> seen;
	const std::vector<SourceLine>* src = nullptr;
	size_t pos = 0;
	int64_t passes = 0, written = 0;
	bool full = false;

	void Warn(int line, const std::string& msg){
		if(!seen.insert({line, msg}).second) return;
		Scene::Warning w;
		w.lineNumber = line;
		w.message = msg;
		warnings.push_back(std::move(w));
	}

	// Reads nodes until the end of the section or of the innermost block.
	// Returns true when that block's own `end` was found. An `end` of an
	// outer block is left for it: the inner one is missing its own.
	bool Parse(std::vector<Node>& into, std::vector<Node::Kind>& open){
		while(pos < src->size()){
			const SourceLine& l = (*src)[pos];
			const std::string bare = Bare(l.text);
			const bool endDo = IsEnd(bare, "do"), endIf = IsEnd(bare, "if");
			if(endDo || endIf){
				const auto want = endDo ? Node::Kind::For : Node::Kind::If;
				if(!open.empty() && open.back() == want){ pos++; return true; }
				if(std::find(open.begin(), open.end(), want) != open.end()) return false;
				Warn(l.number, endDo ? "'end do' without a 'for'" : "'end if' without an 'if'");
				pos++;
				continue;
			}
			Node n;
			n.line = l;
			pos++;
			if(IsForLine(bare) || IsIfLine(bare)){
				n.kind = bare[0] == 'f' ? Node::Kind::For : Node::Kind::If;
				open.push_back(n.kind);
				n.closed = Parse(n.children, open);
				open.pop_back();
				if(!n.closed) Warn(l.number, n.kind == Node::Kind::For
					? "'for' has no 'end do'" : "'if' has no 'end if'");
			} else if(bare == "break"){
				n.kind = Node::Kind::Break;
			}
			into.push_back(std::move(n));
		}
		return false;
	}

	// Only lines inside a loop count towards the limit: what is written out
	// by hand is always kept.
	void Line(const std::string& text, int number, bool looped){
		if(looped && ++written > ForLoop::MAX_LINES){
			full = true;
			Warn(number, "the loops write out more than "
				+ std::to_string(ForLoop::MAX_LINES) + " lines — the rest is left out");
			return;
		}
		out.push_back({text, number});
	}

	// A `.[name].` left over names no loop around this line.
	void CheckLeftover(const std::string& text, int number){
		const std::string bare = Bare(text);
		for(size_t i = bare.find(".["); i != std::string::npos; i = bare.find(".[", i + 1)){
			const size_t close = bare.find("].", i);
			if(close == std::string::npos) return;
			const std::string name = bare.substr(i + 2, close - i - 2);
			if(IsName(name)) Warn(number, "'.[" + name + "].' is not the index of a loop here");
		}
	}

	bool Header(const SourceLine& l, const Indexes& idx, ForHeader& h){
		const std::string shape = "expected 'for NAME in (FROM,TO) do' or 'for NAME in (FROM,TO,STEP) do'";
		std::string s = Substitute(Bare(l.text), idx).substr(3);
		if(!TakeDo(s)){ Warn(l.number, shape); return false; }
		const size_t open = s.find('('), close = s.rfind(')');
		if(open == std::string::npos || close != s.size() - 1 || close < open){
			Warn(l.number, shape); return false;
		}
		const auto words = Words(s.substr(0, open));
		if(words.size() != 2 || words[1] != "in" || !IsName(words[0])){
			Warn(l.number, shape); return false;
		}
		std::vector<std::string> parts(1);
		for(char c : s.substr(open + 1, close - open - 1)){
			if(c == ',') parts.emplace_back();
			else parts.back() += c;
		}
		int64_t v[3] = {0, 0, 0};
		if(parts.size() != 2 && parts.size() != 3){ Warn(l.number, shape); return false; }
		for(size_t k = 0; k < parts.size(); k++){
			// A number, or the index of a loop around this one.
			const int64_t* outer = Find(idx, Trim(parts[k]));
			if(outer) v[k] = *outer;
			else if(!ParseInt(parts[k], v[k])){
				Warn(l.number, "'for': '" + Trim(parts[k]) + "' is not a whole number of at most 9 digits");
				return false;
			}
		}
		h.name = words[0];
		h.from = v[0];
		h.to = v[1];
		h.step = parts.size() == 3 ? v[2] : (h.from > h.to ? -1 : 1);
		if(Find(idx, h.name)){
			Warn(l.number, "'for': the loop around this one already uses the index '"
				+ h.name + "' — pick another name");
			return false;
		}
		if(h.step == 0){ Warn(l.number, "'for': the step can't be 0"); return false; }
		return true;
	}

	bool Operand(const std::string& text, const Indexes& idx, int64_t& v){
		if(const int64_t* p = Find(idx, text)){ v = *p; return true; }
		return ParseInt(text, v);
	}

	bool Condition(const SourceLine& l, const Indexes& idx){
		const std::string shape = "expected 'if NAME == NUMBER do' (or !=, <, <=, >, >=)";
		std::string s = Substitute(Bare(l.text), idx).substr(2);
		if(!TakeDo(s)){ Warn(l.number, shape); return false; }
		static const char* ops[] = {"==", "!=", "<=", ">=", "<", ">"};
		for(const char* op : ops){
			const size_t at = s.find(op);
			if(at == std::string::npos) continue;
			const std::string lt = Trim(s.substr(0, at));
			const std::string rt = Trim(s.substr(at + std::string(op).size()));
			int64_t a = 0, b = 0;
			for(const auto* side : {&lt, &rt}){
				if(Operand(*side, idx, side == &lt ? a : b)) continue;
				Warn(l.number, "'if': '" + *side + "' is not a number or the index of a loop here");
				return false;
			}
			const std::string o(op);
			return o == "==" ? a == b : o == "!=" ? a != b : o == "<=" ? a <= b
				: o == ">=" ? a >= b : o == "<" ? a < b : a > b;
		}
		Warn(l.number, shape);
		return false;
	}

	// Returns true when a `break` was reached.
	bool Emit(const std::vector<Node>& nodes, Indexes& idx, bool inLoop){
		for(const Node& n : nodes){
			if(full && !idx.empty()) return false;
			switch(n.kind){
				case Node::Kind::Line:{
					const std::string t = Substitute(n.line.text, idx);
					CheckLeftover(t, n.line.number);
					Line(t, n.line.number, !idx.empty());
					break;
				}
				case Node::Kind::Break:
					if(inLoop) return true;
					Warn(n.line.number, "'break' outside a 'for' loop (ignored)");
					break;
				case Node::Kind::If:
					// With no `end if`, the rest of the scene is in here: keep it.
					if(!n.closed){
						if(Emit(n.children, idx, inLoop)) return true;
					} else if(Condition(n.line, idx)){
						if(Emit(n.children, idx, inLoop)) return true;
					}
					break;
				case Node::Kind::For:
					if(!n.closed){
						if(Emit(n.children, idx, inLoop)) return true;
					} else Loop(n, idx);
					break;
			}
		}
		return false;
	}

	void Loop(const Node& n, Indexes& idx){
		ForHeader h;
		if(!Header(n.line, idx, h)) return;
		if((h.step > 0 && h.from > h.to) || (h.step < 0 && h.from < h.to)){
			Warn(n.line.number, "'for': counting from " + std::to_string(h.from) + " to "
				+ std::to_string(h.to) + " in steps of " + std::to_string(h.step)
				+ " never runs");
			return;
		}
		for(int64_t v = h.from; h.step > 0 ? v <= h.to : v >= h.to; v += h.step){
			// Counts empty passes too, which write no line.
			if(!full && ++passes > ForLoop::MAX_LINES){
				full = true;
				Warn(n.line.number, "the loops run more than "
					+ std::to_string(ForLoop::MAX_LINES) + " times — the rest is left out");
			}
			if(full) return;
			const size_t start = out.size();
			idx.emplace_back(h.name, v);
			const bool broke = Emit(n.children, idx, true);
			idx.pop_back();
			if(broke || full){
				CloseBraces(start, n.line.number);
				return;
			}
		}
	}

	// `break` inside a run{} (or loop / group) leaves it open: close it, or
	// it would swallow the rest of the scene.
	void CloseBraces(size_t start, int number){
		int depth = 0;
		for(size_t k = start; k < out.size(); k++)
			depth = std::max(0, depth + ForLoop::BraceStep(Bare(out[k].text)));
		for(; depth > 0; depth--) out.push_back({"}", number});
	}
};

} // namespace

namespace ForLoop{

int BraceStep(const std::string& line){
	if(line.empty()) return 0;
	if(line[0] == '}'){
		// `}` or `} \Cue1`, as SceneParser's IsBlockClose.
		const std::string rest = Trim(line.substr(1));
		return rest.empty() || rest[0] == '\\' ? -1 : 0;
	}
	if(line[0] == '{') return 1;
	if(line.find('{') == std::string::npos) return 0;
	if(line.rfind("run", 0) == 0) return Trim(line.substr(3))[0] == '{' ? 1 : 0;
	if(line.rfind("loop(", 0) == 0) return 1;
	if(line.rfind("group ", 0) == 0 || line.rfind("group\t", 0) == 0) return 1;
	return 0;
}

std::vector<SourceLine> Expand(const std::vector<std::string>& lines,
	std::vector<Scene::Warning>& warnings){
	Expander e(warnings);
	std::vector<SourceLine> section;
	bool inside = false;             // [Commands] or [Macro]
	// The sections the parser knows; any other `[...]` line is not a header.
	static const std::set<std::string> headers = {"[options]", "[preload]", "[macro]",
		"[cue]", "[commands]", "[backstage]", "[animation]", "[animations]"};
	for(size_t i = 0; i < lines.size(); i++){
		const std::string bare = Bare(lines[i]);
		std::string low = bare;
		std::transform(low.begin(), low.end(), low.begin(),
			[](unsigned char c){ return (char)std::tolower(c); });
		const bool anyCase = low == "[backstage]" || low == "[animation]" || low == "[animations]";
		const bool exact = bare == "[Options]" || bare == "[Preload]" || bare == "[Macro]"
			|| bare == "[Cue]" || bare == "[Commands]";
		if(headers.count(low) && (anyCase || exact)){
			e.Section(section);
			section.clear();
			inside = bare == "[Commands]" || bare == "[Macro]";
			e.out.push_back({lines[i], (int)i + 1});
		} else if(inside){
			section.push_back({lines[i], (int)i + 1});
		} else{
			e.out.push_back({lines[i], (int)i + 1});
		}
	}
	e.Section(section);
	return std::move(e.out);
}

} // namespace ForLoop

} // namespace SatyrAV
