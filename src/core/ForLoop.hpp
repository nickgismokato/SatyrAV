#pragma once
#include "core/Types.hpp"
#include <string>
#include <vector>

namespace SatyrAV{

// (2.2.0) `for` / `if` / `break` in a scene's [Commands] and [Macro].
//
//     for i in (1,100) do
//         show picture.[i].png
//         if i == 50 do
//             clear
//         end if
//     end do
//
// This works on the *lines* of the scene file, before any command is
// parsed: the blocks are replaced by the plain lines they stand for, and
// the rest of SceneParser never knows they were there. A loop is therefore
// the same as the hand-written lines by construction, and run{}, loop(){},
// group{} and macro work inside it unchanged.
struct SourceLine{
	std::string text;
	int number = 0;     // 1-based line in the file; a loop repeats it
};

namespace ForLoop{

// A show with more lines than this is a typo (`(1,1000000)`), and parsing
// it would hang the show machine.
constexpr int MAX_LINES = 20000;

// Every line of the file with its blocks expanded. Problems are added to
// `warnings`, each once however often its line is repeated.
std::vector<SourceLine> Expand(const std::vector<std::string>& lines,
	std::vector<Scene::Warning>& warnings);

// Nesting a `{ … }` block line adds: +1 for a line that opens a run{},
// loop(){} or group{} (or a brace on its own line), -1 for one that closes
// it, 0 otherwise. `line` is trimmed and has no comment.
int BraceStep(const std::string& line);

} // namespace ForLoop

} // namespace SatyrAV
