#include "subtitleWidget.h"
#include "playerTheme.h"
#include "ui_subtitleWidget.h"
#include <QGlyphRun>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRawFont>
#include <QTextLayout>

subtitleWidget::subtitleWidget(QWidget *parent) : QWidget(parent) {
    Ui::subtitleWidget ui;
    ui.setupUi(this);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    QTextOption options(Qt::AlignHCenter);
    options.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    mLayout.setTextOption(options);
    mLayout.setCacheEnabled(true);
}

void subtitleWidget::setText(const QString &text) {
    QString lines = text;
    lines.replace(u'\n', QChar::LineSeparator);
    if (lines == mLayout.text()) return;
    mLayout.setText(lines);
    mLayoutWidth = 0;
    update();
}

void subtitleWidget::setBitmap(const subtitleBitmapPtr &bitmap) {
    if (bitmap == mBitmap) return;
    const QRect dirty = bitmapRect(mBitmap).united(bitmapRect(bitmap));
    mBitmap = bitmap;
    if (!dirty.isEmpty()) update(dirty);
}

QRect subtitleWidget::bitmapRect(const subtitleBitmapPtr &bitmap) const {
    if (!bitmap) return {};
    QRect bounds;
    for (const auto &tile : bitmap->tiles)
        bounds = bounds.united(QRect(tile.position, tile.image.size()));
    const qreal xScale = qreal(width()) / bitmap->canvas.width();
    const qreal yScale = qreal(height()) / bitmap->canvas.height();
    const QRectF scaled(bounds.x() * xScale, bounds.y() * yScale,
                        bounds.width() * xScale, bounds.height() * yScale);
    return scaled.toAlignedRect().adjusted(-1, -1, 1, 1).intersected(QRect(QPoint(), size()));
}

void subtitleWidget::paintEvent(QPaintEvent *event) {
    QPainter painter(this);
    painter.setClipRegion(event->region());
    if (mBitmap) {
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.scale(qreal(width()) / mBitmap->canvas.width(), qreal(height()) / mBitmap->canvas.height());
        for (const auto &tile : mBitmap->tiles) painter.drawImage(tile.position, tile.image);
        return;
    }
    if (mLayout.text().isEmpty()) return;

    painter.setRenderHint(QPainter::Antialiasing);
    const int horizontalMargin = qMin(24, width() / 16);
    if (width() != mLayoutWidth) updateTextLayout(horizontalMargin);
    painter.translate(horizontalMargin, height() - 4 - mLayout.boundingRect().height());
    const auto &colors = playerThemePalette();
    const QPen outline(colors.captionOutline, qMax(1.6, mLayout.font().pixelSize() / 12.0), Qt::SolidLine,
                       Qt::RoundCap, Qt::RoundJoin);
    painter.strokePath(mGlyphs, outline);
    painter.fillPath(mGlyphs, colors.captionText);
}

void subtitleWidget::updateTextLayout(int horizontalMargin) {
    mLayoutWidth = width();
    const int lineWidth = qMax(1, width() - 2 * horizontalMargin);
    QFont font(QStringLiteral("Microsoft YaHei"));
    font.setPixelSize(qBound(20, lineWidth / 32, 44));
    font.setWeight(QFont::Bold);
    mLayout.setFont(font);

    mLayout.beginLayout();
    qreal top = 0;
    for (auto line = mLayout.createLine(); line.isValid(); line = mLayout.createLine()) {
        line.setLineWidth(lineWidth);
        line.setPosition(QPointF(0, top));
        top += line.height();
    }
    mLayout.endLayout();

    mGlyphs = QPainterPath();
    mGlyphs.setFillRule(Qt::WindingFill);
    const auto runs = mLayout.glyphRuns(0, -1, QTextLayout::RetrieveGlyphIndexes | QTextLayout::RetrieveGlyphPositions);
    for (const auto &run : runs) {
        const auto rawFont = run.rawFont();
        const auto glyphs = run.glyphIndexes();
        const auto positions = run.positions();
        for (qsizetype i = 0; i < glyphs.size(); ++i)
            mGlyphs.addPath(rawFont.pathForGlyph(glyphs[i]).translated(positions[i]));
    }
}
