#pragma once
#include <string>
#include <vector>

namespace SatyrAV{

// (2.2.0) Reads a revy manuscript (`.tex`, revy.sty) and writes it as a
// scene file. TexParser does the LaTeX; this knows what \title, \eta,
// \role and \sings mean.
struct TexDocument{
	struct Line{
		std::string text;
		bool direction = false;   // for the cast, never for the audience
	};
	std::string title;            // "" when the file has none
	int etaSeconds = -1;          // -1 when missing or not understood
	std::vector<std::string> actors;
	std::vector<std::string> ninjas;
	bool hasSong = false;
	bool hasSketch = false;
	std::vector<std::vector<Line>> blocks; // one per \sings
	std::vector<std::string> problems;
};

struct TexImportFile{
	enum class Result{ Written, Unchanged, Failed };
	Result result = Result::Failed;
	std::string tex;              // file name in texfiles/
	std::string ngk;              // file name in scenes/
	std::vector<std::string> problems;
};

struct TexImportReport{
	bool folderFound = true;
	std::vector<TexImportFile> files;
	int written = 0, unchanged = 0, failed = 0;
};

namespace TexReader{

TexDocument Read(const std::string& source);

// A song shows at most this many lines at a time.
constexpr int MAX_LINES_ON_SCREEN = 2;

// "4 minutter", "$4$ min", "2 min 30 sek", "3,5 minutter", "2:30" ... in
// seconds. -1 when it can't be read ("$n$ minutter").
int ParseEta(const std::string& text);

std::string ToNgk(const TexDocument& doc);

// `title` as a file name that works on Windows and Linux, without spaces:
// `Bomber på Cafeen?` is `BomberpåCafeen`.
std::string SafeFileName(const std::string& title);

// Every texfiles/*.tex to scenes/<title>.ngk, always named after its
// \title. Nothing is ever overwritten:
// when that file exists the new one is `<title>_<date>.ngk`, then
// `<title>_<date>-2.ngk`. When one of those already holds exactly what
// would be written, nothing is. `date` is YYYY-MM-DD.
TexImportReport ImportProject(const std::string& projectPath, const std::string& date);
// With today's date.
TexImportReport ImportProject(const std::string& projectPath);

} // namespace TexReader

} // namespace SatyrAV
