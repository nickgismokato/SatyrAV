#pragma once
#include "ui/Popup.hpp"
#include "core/TexReader.hpp"

namespace SatyrAV{

class HelpPopup : public Popup{
public:
	void Draw(Renderer& r, TextRenderer& text) override;

	// Set to true when inside a loaded project
	bool inProject = false;

	// (2.2.0) The result of the TeX import, under the keys.
	void ShowImport(const TexImportReport& report);
	void ClearImport(){ importLines.clear(); }

private:
	struct ImportLine{ std::string text; Colour colour; };
	std::vector<ImportLine> importLines;
};

} // namespace SatyrAV
