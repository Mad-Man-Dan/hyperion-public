// port_wiresheet.cpp -- the wireframes on two slots of the picture atlas (port_ui.h, 44 and 47),
// each cut from the console's as it is first wanted (port_wiresheet.h).
#include <map>
#include <vector>
#include "port_wiresheet.h"
#include "../render/port_console.h"  // PortWireframeCell

void PortWireDraw(int nType, float x, float y, float fSide, UiColor c)
{
  const int CELL = 64, ACROSS = UI_PICTURE_SIDE / CELL, A_SLOT = ACROSS * ACROSS, SHEETS = 2;
  static const int kSlots[SHEETS] = {44, 47};
  static std::vector<unsigned char> s_sheets[SHEETS];
  static std::map<int, int> s_cells;  // by type; -1 for one with no wireframe
  auto it = s_cells.find(nType);
  if (it == s_cells.end()) {
    if (s_cells.size() >= static_cast<size_t>(A_SLOT * SHEETS) || s_sheets[0].empty()) {
      s_cells.clear();
      for (std::vector<unsigned char> &sheet : s_sheets)
        sheet.assign(static_cast<size_t>(UI_PICTURE_SIDE) * UI_PICTURE_SIDE * 4, 0);
    }
    const int n = static_cast<int>(s_cells.size()), nSheet = n / A_SLOT, i = n % A_SLOT;
    std::vector<unsigned char> &sheet = s_sheets[nSheet];
    const bool b = PortWireframeCell(nType, &sheet[(static_cast<size_t>(i / ACROSS * CELL) * UI_PICTURE_SIDE + i % ACROSS * CELL) * 4],
                                     UI_PICTURE_SIDE, CELL);
    UiPictureSet(kSlots[nSheet], sheet.data(), UI_PICTURE_SIDE, UI_PICTURE_SIDE);
    it = s_cells.insert(std::make_pair(nType, b ? n : -1)).first;
  }
  if (it->second < 0)
    return;
  const int i = it->second % A_SLOT;
  const float u = static_cast<float>(i % ACROSS * CELL), v = static_cast<float>(i / ACROSS * CELL);
  UiPicturePart(x, y, fSide, fSide, kSlots[it->second / A_SLOT], u, v, u + CELL, v + CELL, c);
}
