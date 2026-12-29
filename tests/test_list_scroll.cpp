// (2.2.0) Scrolling the cue list: the primed cue is always in view, however
// many rows the cues around it wrap to.

#include <doctest/doctest.h>
#include "core/ListScroll.hpp"
#include <vector>

using namespace SatyrAV;

namespace{

int First(const std::vector<int>& rows, int primed, int maxRows){
	return FirstVisibleItem((int)rows.size(), primed, maxRows, [&](int i){ return rows[i]; });
}

} // namespace

TEST_CASE("List scroll: one row each, as before"){
	const std::vector<int> rows(40, 1);
	CHECK(First(rows, 0, 10) == 0);
	CHECK(First(rows, 5, 10) == 0);
	CHECK(First(rows, 6, 10) == 1);
	CHECK(First(rows, 20, 10) == 15);
	CHECK(First(rows, 39, 10) == 30);   // the last screenful
	CHECK(First({}, 0, 10) == 0);
	CHECK(First({1, 1}, 1, 10) == 0);
}

TEST_CASE("List scroll: the primed item is in view whatever wraps"){
	// A few patterns of wrapping, every primed item, several heights.
	const std::vector<std::vector<int>> lists = {
		std::vector<int>(30, 3),
		{1, 1, 4, 1, 5, 1, 1, 3, 3, 3, 3, 1, 1, 1, 6, 2, 1, 1, 1, 4},
		{9, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 9},
		{1, 1, 1, 1, 1, 1, 1, 1, 1, 12, 1, 1},
	};
	for(const auto& rows : lists){
		for(int maxRows : {4, 7, 10, 19}){
			for(int primed = 0; primed < (int)rows.size(); primed++){
				CAPTURE(maxRows);
				CAPTURE(primed);
				const int first = First(rows, primed, maxRows);
				REQUIRE(first >= 0);
				REQUIRE(first <= primed);
				int top = 0;
				for(int i = first; i < primed; i++) top += rows[i];
				// Whole, or from the top when it is taller than the screen.
				if(rows[primed] <= maxRows) CHECK(top + rows[primed] <= maxRows);
				else CHECK(top == 0);
			}
		}
	}
}
