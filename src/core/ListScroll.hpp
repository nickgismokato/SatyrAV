#pragma once
#include <functional>

namespace SatyrAV{

// (2.2.0) The first item to draw in a list whose items take one or more
// rows (wrapped cues, long cue notes), so that item `primed` is in view.
//
// There is up to half a screen of rows above `primed`, and no empty space
// under the last item while there is something above to show. Counted in
// rows: counting items put a cue below the edge as soon as several above
// it wrapped, which a narrow window makes them do.
inline int FirstVisibleItem(int count, int primed, int maxRows,
	const std::function<int(int)>& rowsOf){
	if(count <= 0 || primed <= 0) return 0;
	if(primed >= count) primed = count - 1;

	// Up from the primed item: half a screen above it, and it must fit too.
	int first = primed;
	int above = 0;
	const int own = rowsOf(primed);
	while(first > 0){
		const int rows = rowsOf(first - 1);
		if(above + rows > maxRows / 2 || above + rows + own > maxRows) break;
		above += rows;
		first--;
	}

	// Near the end, fill the screen from the last item up instead.
	int fromEnd = count - 1;
	int used = rowsOf(count - 1);
	while(fromEnd > 0){
		const int rows = rowsOf(fromEnd - 1);
		if(used + rows > maxRows) break;
		used += rows;
		fromEnd--;
	}
	return first < fromEnd ? first : fromEnd;
}

} // namespace SatyrAV
