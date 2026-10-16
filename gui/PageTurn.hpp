#pragma once

#include "StyleTokens.hpp"

#include <QEasingCurve>
#include <QLineF>
#include <QPixmap>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <QString>
#include <QVariantAnimation>
#include <QWidget>

class QPainter;

namespace zreader {

// ---- settings vocabulary ----

enum class TurnStyle { Curl, Slide, Fade, None };
enum class TurnSpeed { Slow, Normal, Fast };

QString turnStyleId(TurnStyle style);                 // "curl", "slide", "fade", "none"
TurnStyle turnStyleFromId(const QString& id, TurnStyle fallback = TurnStyle::Curl);
QString turnSpeedId(TurnSpeed speed);                 // "slow", "normal", "fast"
TurnSpeed turnSpeedFromId(const QString& id, TurnSpeed fallback = TurnSpeed::Normal);
double turnSpeedFactor(TurnSpeed speed);              // multiplies the duration: 1.5, 1, 0.65

// What one turn will do: the style actually drawn and how long it takes.
struct TurnPlan {
  TurnStyle style = TurnStyle::Curl;
  int durationMs = 450;
  bool reduced = false;  // reduced motion replaced the style with a plain cross-fade
};
// Reduced motion always means a 150 ms cross-fade without any curl or slide (None stays None).
TurnPlan planTurn(TurnStyle style, TurnSpeed speed, bool reducedMotion, const PageTurnTokens& tokens);

// cubic-bezier(.45, .05, .25, 1) from the tokens.
QEasingCurve pageTurnEasing(const PageTurnTokens& tokens);

// ---- the curl ----

// The fold of the turning page. `page` is the rectangle that turns (the right half in two-page mode, else the
// whole view), `e` the progress 0..1. The held corner starts at the lower outer corner and travels to the
// far side while rising and falling back, so the fold line starts as a small diagonal across that corner and
// ends up on the gutter (or the far edge).
struct CurlGeometry {
  bool folded = false;   // false at e == 0: nothing is lifted
  QPointF corner0;       // lower outer corner at rest
  QPointF corner;        // where the held corner is now
  QPointF mid;           // a point on the fold line
  QPointF normal;        // unit vector, perpendicular to the fold, pointing at corner0's side
  QLineF fold;           // the fold line clipped to the page
  QPolygonF flat;        // the part of the page still lying flat
  QPolygonF revealed;    // the part that has lifted away (shows the next page)
  QPolygonF flap;        // the lifted part, laid over the flat side (its back face)
};
CurlGeometry curlGeometry(const QRectF& page, double e, double lift = 0.45);

// Paints one frame of a turn from `from` to `to` over `area`. `e` is how far the turn has gone (0 = `from`,
// 1 = `to`, exactly); `direction` +1 turns forward (the right-hand page lifts and goes left), -1 turns back (the
// same movement played the other way, so the previous page comes back over the current one). `spread` is
// two-page mode (curl from the right half, gutter shadow); single-page mode curls from the right edge. Text is
// copied 1:1 from the pixmaps, never scaled or blurred.
void paintTurnFrame(QPainter& painter, const QRectF& area, const QPixmap& from, const QPixmap& to, double e,
                    int direction, TurnStyle style, bool spread, const PageTurnTokens& tokens);

// ---- the animated overlay ----

// A widget laid over the reading view while a turn plays. The reader hands it a picture of the page before
// (`begin`) and after (`setTarget`) the turn; it animates between them, or follows the pointer while the user
// drags, and hides itself when done. It never takes mouse events.
class PageTurnOverlay : public QWidget {
  Q_OBJECT
 public:
  enum class State { Idle, Waiting, Playing, Dragging, Settling };

  explicit PageTurnOverlay(QWidget* parent = nullptr);

  void setThemeId(const QString& themeId);
  const PageTurnTokens& tokens() const { return *tokens_; }

  // Shows `from` at once. `interactive`: the progress is set with setDragProgress() until release().
  void begin(const QPixmap& from, int direction, const TurnPlan& plan, bool spread, bool interactive);
  // The picture after the turn. A non-interactive turn starts playing now.
  void setTarget(const QPixmap& to);
  bool hasTarget() const { return !to_.isNull(); }
  void setDragProgress(double e);
  // The pointer was let go: completes when the progress passed the token's threshold, else goes back.
  void release();
  // Stops at once and hides, without a signal.
  void abort();
  // After a snap back: hides the overlay.
  void dismiss();
  // Shows the turn at a fixed progress, without animation (screenshots and tests).
  void showFrame(const QPixmap& from, const QPixmap& to, double e, int direction, TurnStyle style, bool spread);

  State state() const { return state_; }
  bool isActive() const { return state_ != State::Idle; }
  double progress() const { return progress_; }
  bool willCommit() const { return progress_ >= tokens_->commitThreshold; }
  int direction() const { return direction_; }
  const TurnPlan& plan() const { return plan_; }

 signals:
  // The turn ended: committed = the page stays turned (the overlay has hidden itself); false = it went back, the
  // overlay stays up until dismiss() so the caller can put the page back underneath first.
  void settled(bool committed);

 protected:
  void paintEvent(QPaintEvent*) override;

 private:
  void startPlay();
  void startSettle(bool commit);
  void finish(bool commit);

  const PageTurnTokens* tokens_;
  State state_ = State::Idle;
  QPixmap from_, to_;
  int direction_ = 1;
  TurnPlan plan_;
  bool spread_ = false;
  bool interactive_ = false;
  bool releasePending_ = false;
  double progress_ = 0.0;
  QVariantAnimation anim_;
};

}  // namespace zreader
