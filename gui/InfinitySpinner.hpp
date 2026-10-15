#pragma once

#include <QColor>
#include <QSize>
#include <QVariantAnimation>
#include <QWidget>

class QPainter;

namespace zreader {

// Reader themes the spinner knows about. The outline takes a muted colour from
// the theme; the green segment is the same in all of them.
enum class SpinnerTheme { Light, Sepia, Dark };

// zterminal's green: ANSI green (colour 2) of its default "xterm" colour scheme,
// qRgb(0, 205, 0), from core/ColorScheme.cpp in the zterminal checkout.
QColor zterminalGreen();
// Faint outline colour for a theme (opaque; the spinner applies its own alpha).
QColor spinnerOutlineColor(SpinnerTheme theme);

// The busy indicator: an infinity symbol (lemniscate of Bernoulli) drawn as a
// faint outline, with a small glowing green segment that continuously cycles
// around it. Used for import, indexing and loading a book.
//
// Lightweight: one QPainterPath outline and a few strokes per frame, no assets.
// The animation (a looping QVariantAnimation, about 60 fps) runs only between
// start() and stop(), and is paused while the widget is hidden. A stopped
// spinner shows just the outline.
class InfinitySpinner : public QWidget {
  Q_OBJECT
  Q_PROPERTY(qreal scale READ scale WRITE setScale)
  Q_PROPERTY(int periodMs READ periodMs WRITE setPeriodMs)

 public:
  static constexpr int kBaseWidth = 48;
  static constexpr int kBaseHeight = 24;

  explicit InfinitySpinner(QWidget* parent = nullptr);

  void start();
  void stop();
  bool isSpinning() const { return spinning_; }

  // Size hint is 48x24 times the scale (the widget also paints correctly at any
  // size a layout gives it; the curve keeps its 2:1 shape, centred).
  qreal scale() const { return scale_; }
  void setScale(qreal scale);
  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

  // Lap time of the segment.
  int periodMs() const { return periodMs_; }
  void setPeriodMs(int ms);

  void setTheme(SpinnerTheme theme);
  SpinnerTheme theme() const { return theme_; }
  // Overrides the theme's outline colour.
  void setOutlineColor(const QColor& color);
  QColor outlineColor() const { return outline_; }

  // Position of the segment head, 0..1 around the curve. Set by the animation;
  // settable for rendering a specific frame.
  double phase() const { return phase_; }
  void setPhase(double phase);

  // True while the animation is actually ticking (spinning and visible).
  bool isAnimating() const { return anim_.state() == QAbstractAnimation::Running; }

  // The painting routine, usable on any paint device (splash screen, About box).
  // Draws into `rect`; the segment is drawn only when `withSegment` is true.
  static void paintSpinner(QPainter* painter, const QRectF& rect, double phase, const QColor& outline,
                           bool withSegment);

 protected:
  void paintEvent(QPaintEvent* event) override;
  void showEvent(QShowEvent* event) override;
  void hideEvent(QHideEvent* event) override;

 private:
  void updateAnimationState();

  QVariantAnimation anim_;
  bool spinning_ = false;
  qreal scale_ = 1.0;
  int periodMs_ = 1400;
  SpinnerTheme theme_ = SpinnerTheme::Light;
  QColor outline_;
  double phase_ = 0.0;
};

}  // namespace zreader
