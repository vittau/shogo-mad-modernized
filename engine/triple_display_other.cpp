// The desktop's side of triple-monitor mode where there's no AppKit: nothing
// to hide, and one desktop spans the displays.
#include "engine/triple_display.h"

namespace shogo {
bool separateSpaces() { return false; }
void spanPresentation(bool) {}
}  // namespace shogo
