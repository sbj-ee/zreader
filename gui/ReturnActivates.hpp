#pragma once

class QAbstractItemView;

namespace zreader {

// Makes Return / Enter emit activated() for the current item, as Qt does everywhere except macOS (there the key is only an
// edit trigger, and is ignored when the view does not edit). A no-op on other platforms. Call once per view.
void returnActivates(QAbstractItemView* view);

}  // namespace zreader
