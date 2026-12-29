#include "ui/HelpPopup.hpp"
#include "core/Version.hpp"
#include <algorithm>

namespace SatyrAV{

void HelpPopup::ShowImport(const TexImportReport& report){
	importLines.clear();
	if(!report.folderFound){
		importLines.push_back({"The project has no texfiles/ folder", Colours::ORANGE});
		return;
	}
	if(report.files.empty()){
		importLines.push_back({"No .tex files in texfiles/", Colours::ORANGE});
		return;
	}
	int withProblems = 0;
	for(const auto& f : report.files) if(!f.problems.empty()) withProblems++;
	importLines.push_back({std::to_string(report.written) + " written, "
		+ std::to_string(report.unchanged) + " unchanged, "
		+ std::to_string(report.failed) + " failed",
		report.failed ? Colours::ORANGE : Colours::LIME_GREEN});
	if(withProblems){
		importLines.push_back({std::to_string(withProblems)
			+ " with something missing, see the log", Colours::ORANGE});
	}
}

namespace{

struct KeyRow{ const char* keys; const char* what; }; // no `what`: a heading

const std::vector<KeyRow> GENERAL = {
	{"General", nullptr},
	{"H", "Toggle this help menu"},
	{"D", "Toggle debug menu"},
	{"ESC", "Go back / quit"},
	{"ENTER", "Select / confirm"},
	{"SHIFT+ENTER", "Step back (no undo)"},
	{"TAB", "Next field (in forms)"},
	{"UP/DOWN", "Navigate"},
};
const std::vector<KeyRow> PROJECT = {
	{"In a project", nullptr},
	{"RIGHT", "Enter akt/scene/commands"},
	{"LEFT", "Go back a column"},
	{"ENTER", "Execute current command"},
	{"SHIFT+UP/DOWN", "Jump 5 items"},
	{"CTRL+UP/DOWN", "Jump to top / bottom"},
	{"K", "Toggle video pause"},
	{", / .", "Video back / forward 5 s"},
	{"SHIFT+,", "Restart video"},
	{"M", "Toggle music pause"},
	{"U", "Reload scene files from disk"},
	{"O", "Mark last cue's line in fix-it"},
	{"C", "Project scanner"},
	{"BACKSPACE", "Clear the slave (clearAll)"},
	{"F1-F12", "Sounds ([Hotkeys] in schema)"},
};
const std::vector<KeyRow> IMPORT = {
	{"With this menu open", nullptr},
	{"T", "Import texfiles/*.tex"},
};
const std::vector<KeyRow> MENUS = {
	{"Menus", nullptr},
	{"UP/DOWN", "Select option"},
	{"ENTER", "Confirm selection"},
	{"ESC", "Return to main menu"},
};

} // namespace

// Two columns in a project, so it fits a 720-high master. The font is
// proportional, so the columns are measured.
void HelpPopup::Draw(Renderer& r, TextRenderer& text){
	if(!visible) return;

	const int lineH = text.GetLineHeight() + 2;
	const int gap = 16, colGap = 36, margin = 20;

	std::vector<KeyRow> left = GENERAL;
	std::vector<KeyRow> right;
	const auto& second = inProject ? IMPORT : MENUS;
	left.insert(left.end(), second.begin(), second.end());
	if(inProject) right = PROJECT;

	const std::string contact = "Contact: nickvillumlaursen@gmail.com";
	const std::string ver = "SatyrAV v" + std::string(SATYR_AV_VERSION);

	struct Widths{ int keys = 0, total = 0; };
	auto measure = [&](const std::vector<KeyRow>& rows){
		Widths w;
		int what = 0;
		for(const auto& k : rows){
			if(!k.what){ w.total = std::max(w.total, text.MeasureWidth(k.keys)); continue; }
			w.keys = std::max(w.keys, text.MeasureWidth(k.keys));
			what = std::max(what, text.MeasureWidth(k.what));
		}
		w.total = std::max(w.total, margin + w.keys + gap + what);
		return w;
	};
	Widths lw = measure(left);
	const Widths rw = measure(right);
	lw.total = std::max(lw.total, text.MeasureWidth(contact));
	for(const auto& l : importLines) lw.total = std::max(lw.total, margin + text.MeasureWidth(l.text));

	// The left column also holds the result of an import and the contact.
	const int leftLines = (int)left.size() + (int)importLines.size() + 3;
	const int lines = std::max(leftLines, (int)right.size());
	const int width = margin * 2 + lw.total + (right.empty() ? 0 : colGap + rw.total);
	DrawBox(r, text, "Help - Controls", width, lines * lineH + 60);

	auto* renderer = r.GetMaster();
	const Colour dim = {0x88, 0x88, 0x88, 0xFF};
	auto column = [&](const std::vector<KeyRow>& rows, const Widths& w, int x){
		int y = boxY + 40;
		for(const auto& k : rows){
			if(!k.what) text.DrawText(renderer, k.keys, x, y, UiColours::Accent());
			else{
				text.DrawText(renderer, k.keys, x + margin, y, Colours::WHITE);
				text.DrawText(renderer, k.what, x + margin + w.keys + gap, y, Colours::WHITE);
			}
			y += lineH;
		}
		return y;
	};
	const int x = boxX + margin;
	int y = column(left, lw, x);
	for(const auto& l : importLines){
		text.DrawText(renderer, l.text, x + margin, y, l.colour);
		y += lineH;
	}
	y = boxY + 40 + (lines - 2) * lineH;
	text.DrawText(renderer, contact, x, y, dim);
	text.DrawText(renderer, ver, x, y + lineH, dim);
	column(right, rw, x + lw.total + colGap);
}

} // namespace SatyrAV
